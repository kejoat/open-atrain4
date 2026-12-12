#include "oa4/editor_ui/shell.hpp"

#include <imgui.h>
#include <imgui_internal.h>  // DockBuilder (docking branch)

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>

#include "oa4/app/keymap.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor_ui/plain.hpp"
#include "oa4/editor_ui/tool_texts.hpp"
#include "oa4/editor_ui/ui_scale.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/preview.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/ui/disabled.hpp"

namespace oa4::editor_ui {

namespace fs = std::filesystem;

namespace {

// The tools that use the working level (#70, proposal #71 items 6 and 11).
bool uses_working_level(Tool tool) noexcept {
    return tool == Tool::select || tool == Tool::rail || tool == Tool::road || tool == Tool::station ||
           tool == Tool::demolish || tool == Tool::vehicle;
}

constexpr std::int32_t kMaxBrush = 9;

std::string hex(unsigned v, int digits) {
    return std::format("{:0{}X}", v, digits);
}

bool same_view(const render::MapViewport& a, const render::MapViewport& b) noexcept {
    return a.cell_x == b.cell_x && a.cell_y == b.cell_y && a.origin == b.origin && a.redraw == b.redraw &&
           a.deepest_level == b.deepest_level && a.zoom == b.zoom && a.rotated == b.rotated && a.scroll == b.scroll;
}

// Copies a std::string into a fixed buffer for ImGui::InputText.
template <std::size_t N>
void to_buffer(std::array<char, N>& buf, const std::string& s) {
    const std::size_t n = std::min(s.size(), N - 1);
    std::copy_n(s.begin(), n, buf.begin());
    buf[n] = '\0';
}

}  // namespace

bool is_original_folder(const fs::path& folder) {
    std::ifstream in(folder / std::string{save::kSidecarFileName}, std::ios::binary);
    if (!in) {
        return true;
    }
    std::ostringstream text;
    text << in.rdbuf();
    try {
        const save::Sidecar side = save::Sidecar::from_json_text(text.str());
        const save::Json* map = side.unknown.find("map");
        return map == nullptr || !map->is_object() || map->find("provenance") == nullptr;
    } catch (const std::exception& e) {
        OA4_LOG_WARN("editor.io", "{}: OPENA4.JSON unreadable ({}); treated as an original map", log::path_str(folder),
                     e.what());
        return true;
    }
}

EditorShell::EditorShell(const EditorResources& resources, EditorConfig config)
    : res_(resources),
      config_(std::move(config)),
      lang_(config_.lang),
      ui_scale_(clamp_ui_scale(config_.ui_scale)),
      expert_(config_.expert),
      generate_(resources.tables) {
    if (res_.graphics == nullptr) {
        throw editor::EditorError("editor shell: no map graphics");
    }
    renderer_ = std::make_unique<render::MapRenderer>(*res_.graphics, res_.view_tables);
    thumbs_ = std::make_unique<ThumbnailCache>(res_.tables, renderer_.get(), res_.palette);
    ghost_.emplace(&res_.palette);
    view_state_.mesh = res_.view_tables.view.season_shift;
    if (config_.autosave && !config_.user_root.empty()) {
        autosaver_ = std::make_unique<editor::Autosaver>(editor::editor_dirs(config_.user_root).autosave);
    }
    OA4_LOG_INFO("editor.ui", "editor shell ready (language {}, {} graphics, user folder '{}', {} mode)",
                 lang_ == Lang::de ? "de" : "en", res_.preview ? "preview" : "game", log::path_str(config_.user_root),
                 expert_ ? "expert" : "simple");
}

void EditorShell::set_expert(bool on) {
    if (on == expert_) {
        return;
    }
    expert_ = on;
    if (!on) {
        // Simple mode always keeps the game's rules (#71): no format-tier edits, no raw stacks.
        TransportSettings& s = transport_.settings();
        s.strictness = editor::Strictness::game_rules;
        for (TrackMode* m : {&s.rail, &s.road}) {
            if (*m == TrackMode::portal || *m == TrackMode::piece) {
                *m = TrackMode::track;
            }
        }
        catalogue_.set_raw_ground(false);
    }
    OA4_LOG_INFO("editor.ui", "{} mode", on ? "expert" : "simple");
    if (config_.on_expert_changed) {
        config_.on_expert_changed(on);
    }
}

bool EditorShell::uses_brush() const noexcept {
    return tool_ == Tool::height || tool_ == Tool::ground || (tool_ == Tool::tower && tower_.town_surface());
}

std::string EditorShell::refusal(const editor::Result& r) const {
    return with_detail(plain_refusal(r, lang_), r.message, expert_);
}

EditorShell::~EditorShell() = default;

// --- files ------------------------------------------------------------------------------------------------------

void EditorShell::replace_document(std::unique_ptr<editor::Document> doc, fs::path folder, bool read_only) {
    if (stroke_open_) {
        end_stroke();
    }
    doc_ = std::move(doc);
    folder_ = std::move(folder);
    read_only_ = read_only;
    map_.reset();
    drawn_hash_.clear();
    picture_dirty_ = true;
    selection_.reset();
    markers_.clear();
    blocking_.clear();
    findings_.clear();
    findings_hash_.clear();
    marker_cells_.clear();
}

void EditorShell::new_blank(unsigned profile) {
    OA4_LOG_SCOPE("EditorShell::new_blank", "profile={}", profile);
    replace_document(editor::Document::create_blank(res_.tables, profile), {}, false);
    set_status(Str::status_opened, doc_->display_name());
}

bool EditorShell::generate_map(const mapgen::Params& params) {
    OA4_LOG_SCOPE("EditorShell::generate_map", "seed={}",
                  params.seed ? std::to_string(*params.seed) : std::string{"-"});
    try {
        auto doc = mapgen::generate(params, res_.tables);
        doc->clear_history();
        replace_document(std::move(doc), {}, false);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("editor.ui", "generate map: {}", e.what());
        status_ = e.what();
        return false;
    }
    set_status(Str::status_opened, doc_->display_name());
    return true;
}

bool EditorShell::accept_generated() {
    generate_.wait();
    auto doc = generate_.take();
    if (!doc) {
        status_ = generate_.error().empty() ? "no generated map to open" : generate_.error();
        OA4_LOG_WARN("editor.ui", "accept generated map: {}", status_);
        return false;
    }
    replace_document(std::move(doc), {}, false);
    set_status(Str::status_opened, doc_->display_name());
    return true;
}

bool EditorShell::new_cleared_copy() {
    OA4_LOG_SCOPE("EditorShell::new_cleared_copy", "source={}", doc_ ? doc_->name() : std::string{"-"});
    if (!doc_) {
        return false;
    }
    replace_document(editor::Document::create_cleared_copy(*doc_), {}, false);
    set_status(Str::status_opened, doc_->display_name());
    return true;
}

bool EditorShell::open(const fs::path& folder) {
    OA4_LOG_SCOPE("EditorShell::open", "folder={}", log::path_str(folder));
    try {
        if (editor::looks_like_package(folder)) {
            // A map of a mod package (M9.11): read-only like an original; "Save as" copies it into the editor folder.
            const auto maps = editor::package_maps(folder, originals());
            if (maps.empty()) {
                throw editor::EditorError(std::format("{} has no map (maps/<folder>/map.json)", log::path_str(folder)));
            }
            auto doc = editor::import_package_map(folder, maps.front().folder, res_.tables, originals());
            replace_document(std::move(doc), {}, true);
            OA4_LOG_INFO("editor.io", "opened '{}' from the package {} (maps/{}; {} map(s) in it)",
                         doc_->display_name(), log::path_str(folder), maps.front().folder, maps.size());
            set_status(Str::status_opened, std::format("{} (maps/{})", doc_->display_name(), maps.front().folder));
            return true;
        }
        save::IoReport report;
        auto doc = editor::Document::open(folder, res_.tables, report);
        const bool original = is_original_folder(folder);
        replace_document(std::move(doc), folder, original);
        OA4_LOG_INFO("editor.io", "opened '{}' from {}{}", doc_->display_name(), log::path_str(folder),
                     original ? " (original map: read-only, E8)" : "");
        set_status(Str::status_opened, doc_->display_name());
        return true;
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("editor.io", "cannot open {}: {}", log::path_str(folder), e.what());
        set_status(Str::status_open_failed, e.what());
        return false;
    }
}

fs::path EditorShell::default_save_folder() const {
    const fs::path root = config_.user_root.empty() ? fs::current_path() : config_.user_root;
    return editor::editor_dirs(root).maps / editor::folder_name(doc_ ? doc_->name() : std::string{});
}

bool EditorShell::save_as(const fs::path& folder) {
    OA4_LOG_SCOPE("EditorShell::save_as", "folder={}", log::path_str(folder));
    if (!doc_) {
        return false;
    }
    std::error_code ec;
    if (!folder_.empty() && read_only_ && fs::equivalent(folder, folder_, ec)) {
        OA4_LOG_WARN("editor.io", "save as {} refused: that is the original map the document came from",
                     log::path_str(folder));
        set_status(Str::status_read_only_target);
        return false;
    }
    if (fs::exists(folder / "AV.DAT", ec) && is_original_folder(folder)) {
        OA4_LOG_WARN("editor.io", "save as {} refused: the folder holds a map the editor did not write",
                     log::path_str(folder));
        set_status(Str::status_target_exists);
        return false;
    }
    const save::IoReport report = doc_->save(folder);
    if (!report.ok()) {
        OA4_LOG_ERROR("editor.io", "save as {} failed: {}", log::path_str(folder), report.summary());
        set_status(Str::status_save_failed, report.summary());
        return false;
    }
    // #433: every saved map gets the preview the Own maps list shows; a failure is no reason to fail the save.
    try {
        mapgen::write_preview(*doc_, folder);
    } catch (const std::exception& e) {
        OA4_LOG_WARN("editor.io", "no preview written to {}: {}", log::path_str(folder), e.what());
    }
    folder_ = folder;
    read_only_ = false;
    OA4_LOG_INFO("editor.io", "saved '{}' to {} (hash {})", doc_->name(), log::path_str(folder), doc_->state_hash());
    set_status(Str::status_saved, log::path_str(folder));
    return true;
}

bool EditorShell::save() {
    if (!doc_) {
        return false;
    }
    if (read_only_ || folder_.empty()) {
        OA4_LOG_INFO("editor.io", "save: {} - Save as needed", read_only_ ? "original map is read-only" : "new map");
        save_dialog_ = true;
        return false;
    }
    return save_as(folder_);
}

// --- export -----------------------------------------------------------------------------------------------------

const mods::OriginalFiles& EditorShell::originals() {
    if (!originals_) {
        originals_ = std::make_unique<mods::OriginalFiles>(mods::OriginalFiles::from(content::EditionDb::builtin()));
        OA4_LOG_DEBUG("editor.export", "original-file guard: {} known files", originals_->size());
    }
    return *originals_;
}

bool EditorShell::finish_export(editor::ExportResult r) {
    blocking_ = std::move(r.blocking);
    if (!blocking_.empty()) {
        std::vector<Marker> marks;
        for (const editor::Finding& f : blocking_) {
            if (f.has_cell()) {
                marks.push_back({.cell = {f.x, f.y}, .text = std::format("[{}] {}", f.rule, f.message)});
            }
        }
        set_markers(std::move(marks));
    }
    std::string detail = r.message;
    for (const std::string& n : r.notes) {
        detail += " / " + n;
    }
    set_status(r.ok ? Str::status_exported : Str::status_export_refused, detail);
    return r.ok;
}

bool EditorShell::export_map(const fs::path& folder, bool overwrite) {
    if (!doc_) {
        return false;
    }
    if (stroke_open_) {
        end_stroke();
    }
    return finish_export(editor::export_map(*doc_, folder, {.validate = {}, .overwrite = overwrite}));
}

bool EditorShell::export_scenario_save(const fs::path& folder, bool overwrite) {
    if (!doc_) {
        return false;
    }
    if (stroke_open_) {
        end_stroke();
    }
    return finish_export(editor::export_scenario_save(*doc_, folder, {.validate = {}, .overwrite = overwrite}));
}

bool EditorShell::export_package(const fs::path& out, const editor::PackageSettings& settings, bool overwrite) {
    if (!doc_) {
        return false;
    }
    if (stroke_open_) {
        end_stroke();
    }
    return finish_export(
        editor::export_package(*doc_, out, settings, originals(), {.validate = {}, .overwrite = overwrite}));
}

bool EditorShell::export_scenario_save_to_dosbox(unsigned slot, bool overwrite, bool backup) {
    if (!doc_) {
        return false;
    }
    if (config_.dosbox_drive_c.empty()) {
        return finish_export({.ok = false, .message = "set the DOSBox drive C folder first"});
    }
    if (stroke_open_) {
        end_stroke();
    }
    return finish_export(editor::export_scenario_save_to_dosbox(*doc_, config_.dosbox_drive_c, slot,
                                                                {.validate = {}, .overwrite = overwrite}, backup));
}

bool EditorShell::copy_to_dosbox(unsigned slot, bool overwrite, bool backup) {
    if (!doc_) {
        return false;
    }
    if (config_.dosbox_drive_c.empty()) {
        return finish_export({.ok = false, .message = "set the DOSBox drive C folder first"});
    }
    const fs::path root = config_.user_root.empty() ? fs::current_path() : config_.user_root;
    const fs::path staging = root / "editor" / "dosbox" / editor::folder_name(doc_->name());
    if (!export_map(staging, true)) {
        return false;
    }
    return finish_export(editor::copy_to_dosbox(staging, config_.dosbox_drive_c, slot, overwrite, backup));
}

void EditorShell::set_dosbox_drive_c(const fs::path& drive_c) {
    if (drive_c == config_.dosbox_drive_c) {
        return;
    }
    OA4_LOG_INFO("editor.ui", "DOSBox drive C: {}", log::path_str(drive_c));
    config_.dosbox_drive_c = drive_c;
    if (config_.on_dosbox_drive_c_changed) {
        config_.on_dosbox_drive_c_changed(drive_c);
    }
}

// --- edits ------------------------------------------------------------------------------------------------------

void EditorShell::begin_stroke(const char* label) {
    if (!doc_ || stroke_open_) {
        return;
    }
    OA4_LOG_DEBUG("editor.ui", "stroke '{}' begins (tool {}, brush {})", label, static_cast<int>(tool_), brush_);
    doc_->begin(label);
    stroke_open_ = true;
    stroke_cells_.clear();
}

void EditorShell::stroke_height(render::Point cell, int delta) {
    if (!doc_) {
        return;
    }
    const bool own = !stroke_open_;
    if (own) {
        begin_stroke(delta > 0 ? "raise height" : "lower height");
    }
    const auto& mh = doc_->map().mh;
    for (const render::Point c : brush_cells(cell, brush_)) {
        if (std::ranges::find(stroke_cells_, c) != stroke_cells_.end()) {
            continue;  // one change per cell and stroke
        }
        stroke_cells_.push_back(c);
        const int now = mh[static_cast<std::size_t>(c.y) * world::kMapSize + static_cast<std::size_t>(c.x)] & 0x3F;
        const int want = std::clamp(now + delta, 0, 63);
        if (want == now) {
            continue;
        }
        const editor::Result r = doc_->execute(editor::SetHeight{.x = c.x, .y = c.y, .height = want});
        if (!r.ok()) {
            OA4_LOG_WARN("editor.ui", "height ({}, {}) {} -> {} refused: {}", c.x, c.y, now, want, r.message);
            set_status(Str::status_refused, refusal(r));
        }
    }
    if (own) {
        end_stroke();
    }
}

std::optional<editor::Surface> EditorShell::painted_surface() const noexcept {
    if (tool_ == Tool::tower) {
        return tower_.town_surface();
    }
    if (tool_ == Tool::ground && !(expert_ && catalogue_.raw_ground())) {
        return catalogue_.ground_surface();
    }
    return std::nullopt;
}

editor::SurfacePlan EditorShell::surface_plan(render::Point cell, editor::Surface s) const {
    return editor::surface_commands(doc_->map(), cell.x, cell.y, s, catalogue_.forest_stage(),
                                    {.under_track = expert_});
}

std::string EditorShell::surface_reason(const editor::SurfacePlan& p, render::Point cell) const {
    return with_detail(surface_refusal_text(p.refusal, p.cell, lang_),
                       std::format("({}, {}) L{}: {} sprite 0x{:02X}", cell.x, cell.y, p.cell.level,
                                   editor::cell_kind_name(p.cell.kind), p.cell.sprite),
                       expert_);
}

bool EditorShell::paint_surface(render::Point c, editor::Surface s) {
    const editor::SurfacePlan p = surface_plan(c, s);
    if (!p.ok()) {
        OA4_LOG_DEBUG("editor.ui", "paint {} ({}, {}) refused: {}", editor::surface_name(s), c.x, c.y,
                      editor::cell_kind_name(p.cell.kind));
        set_status(Str::status_refused, surface_reason(p, c));
        return false;
    }
    for (const editor::Command& cmd : p.commands) {
        const editor::Result r = doc_->execute(cmd);
        if (!r.ok()) {
            OA4_LOG_WARN("editor.ui", "paint {} ({}, {}) refused: {}", editor::surface_name(s), c.x, c.y, r.message);
            set_status(Str::status_refused, refusal(r));
            return false;
        }
    }
    return true;
}

void EditorShell::paint(render::Point cell, bool build_over) {
    const std::optional<editor::Surface> surface = painted_surface();
    if (!doc_ || (tool_ != Tool::ground && tool_ != Tool::building && !surface)) {
        return;
    }
    const bool own = !stroke_open_;
    if (own) {
        begin_stroke(tool_ == Tool::ground ? "paint ground" : (surface ? "paint town" : "place building"));
    }
    const editor::Brush& b = tool_ == Tool::ground ? catalogue_.ground_brush() : catalogue_.building_brush();
    const std::vector<render::Point> cells =
        tool_ != Tool::building ? brush_cells(cell, brush_) : std::vector<render::Point>{cell};
    for (const render::Point c : cells) {
        if (std::ranges::find(stroke_cells_, c) != stroke_cells_.end()) {
            continue;  // one paint per cell and stroke
        }
        stroke_cells_.push_back(c);
        if (surface) {
            // Ground types and town houses (#71 items 2, 12): the stack follows the type and the cell's height.
            (void)paint_surface(c, *surface);
            continue;
        }
        // Buildings always stand on the ground with their real footprint (#70): no working level, no brush.
        const std::optional<std::int32_t> level = tool_ == Tool::building ? std::nullopt : working_level_;
        if (build_over && tool_ == Tool::building) {
            // Shift + click (#242): what stands on the cell goes first, in the same step; nothing there is no refusal.
            (void)doc_->execute(editor::SimCommand{
                sim::cmd::Demolish{.x = c.x, .y = c.y, .level = doc_->map().ground_level(c.x, c.y)}});
        }
        for (const editor::Command& cmd : editor::paint_commands(b, doc_->map(), c.x, c.y, level)) {
            const editor::Result r = doc_->execute(cmd);
            if (!r.ok()) {
                OA4_LOG_WARN("editor.ui", "paint ({}, {}) refused: {}", c.x, c.y, r.message);
                set_status(Str::status_refused, refusal(r));
                break;
            }
        }
    }
    if (own) {
        end_stroke();
    }
}

void EditorShell::clear_town(render::Point cell) {
    if (!doc_ || tool_ != Tool::tower) {
        return;
    }
    begin_stroke("clear town");
    for (const render::Point c : brush_cells(cell, brush_)) {
        const editor::CellKind k = editor::describe_cell(doc_->map(), c.x, c.y).kind;
        if (k == editor::CellKind::houses || k == editor::CellKind::apartments) {
            (void)paint_surface(c, editor::Surface::open_land);
        }
    }
    end_stroke();
}

void EditorShell::pick_ground(render::Point cell) {
    if (!doc_) {
        return;
    }
    if (expert_ && catalogue_.raw_ground()) {
        catalogue_.pick(*doc_, cell.x, cell.y);
        return;
    }
    const std::optional<editor::SurfacePick> p = editor::pick_surface(doc_->map(), cell.x, cell.y);
    const bool ground = p && std::ranges::find(editor::kGroundSurfaces, p->surface) != editor::kGroundSurfaces.end();
    if (!ground) {
        const editor::CellInfo info = editor::describe_cell(doc_->map(), cell.x, cell.y);
        status_ = std::format("{} {}", tr(Str::hint_no_ground, lang_), cell_kind_label(info.kind, lang_));
        return;
    }
    catalogue_.set_ground_surface(p->surface,
                                  p->surface == editor::Surface::forest ? p->stage : catalogue_.forest_stage());
    status_ = std::format(
        "{}: {}", tr(Str::ground_taken, lang_),
        p->surface == editor::Surface::forest ? forest_stage_label(p->stage, lang_) : surface_label(p->surface, lang_));
}

void EditorShell::stroke_terrain(render::Point cell, bool secondary) {
    if (!doc_) {
        return;
    }
    const bool own = !stroke_open_;
    if (own || !terrain_.in_stroke()) {
        terrain_.start(*doc_, cell, secondary);
    }
    if (own) {
        begin_stroke(terrain_.stroke_label().c_str());
    }
    if (const std::optional<editor::TerrainEdit> e = terrain_.next(cell, brush_ - 1)) {
        const editor::Result r = doc_->execute(*e);
        if (!r.ok()) {
            OA4_LOG_WARN("editor.ui", "terrain refused: {}", r.message);
            set_status(Str::status_refused, refusal(r));
        }
    }
    if (own) {
        end_stroke();
    }
}

void EditorShell::demolish(render::Point cell) {
    if (!doc_) {
        return;
    }
    const std::int32_t level = working_level_.value_or(doc_->map().ground_level(cell.x, cell.y));
    const editor::Result r =
        doc_->execute(editor::SimCommand{sim::cmd::Demolish{.x = cell.x, .y = cell.y, .level = level}});
    if (!r.ok()) {
        set_status(Str::status_refused, refusal(r));
    }
}

bool EditorShell::is_transport_tool() const noexcept {
    return tool_ == Tool::rail || tool_ == Tool::road || tool_ == Tool::station || tool_ == Tool::demolish;
}

std::int32_t EditorShell::transport_level(render::Point cell) const {
    const int ground = doc_ ? doc_->map().ground_level(std::clamp(cell.x, 0, world::kMapSize - 1),
                                                       std::clamp(cell.y, 0, world::kMapSize - 1))
                            : 3;
    // Tracks, stations and stops exist on levels 0..11 (DR); buildings up to 15.
    return std::clamp(working_level_.value_or(ground), 0, tool_ == Tool::demolish ? 15 : sim::transport::kDrLevels - 1);
}

bool EditorShell::run_tool_command(const ToolCommand& c) {
    if (!doc_) {
        return false;
    }
    if (!c.command) {
        OA4_LOG_WARN("editor.ui", "{}: no command ({})", c.label.empty() ? "tool" : c.label, c.refusal);
        set_status(Str::status_refused, TransportTool::reason({.message = c.refusal}, lang_, expert_));
        return false;
    }
    if (stroke_open_) {
        end_stroke();
    }
    begin_stroke(c.label.empty() ? std::string{editor::name(*c.command)}.c_str() : c.label.c_str());
    const editor::Result r = doc_->execute(*c.command);
    end_stroke();
    if (!r.ok()) {
        // The station tool's status codes have their own sentences (TransportTool::reason).
        const TransportPreview p{.message = r.message,
                                 .code = r.sim.code,
                                 .station = tool_ == Tool::station,
                                 .command = c.command,
                                 .result = r};
        set_status(Str::status_refused, TransportTool::reason(p, lang_, expert_));
        return false;
    }
    status_ = r.message.empty() ? editor::to_string(*c.command) : r.message;
    return true;
}

bool EditorShell::transport_click(render::Point cell, bool remove) {
    if (!doc_ || !is_transport_tool()) {
        return false;
    }
    return run_tool_command(transport_.command(*doc_, tool_, cell, cell, transport_level(cell), remove));
}

bool EditorShell::transport_drag(render::Point start, render::Point end, bool remove) {
    if (!doc_ || !is_transport_tool()) {
        return false;
    }
    return run_tool_command(transport_.command(*doc_, tool_, start, end, transport_level(start), remove));
}

bool EditorShell::tower_click(render::Point cell, bool remove) {
    if (!doc_ || tool_ != Tool::tower) {
        return false;
    }
    if (tower_.town_surface()) {
        // Small houses and apartment blocks: one brush application (the map input paints whole strokes).
        if (remove) {
            clear_town(cell);
        } else {
            paint(cell);
        }
        return true;
    }
    if (const std::string why = tower_refusal(cell, remove); !why.empty()) {
        set_status(Str::status_refused, why);
        return false;
    }
    tower_.apply_rules(doc_->city(), transport_.settings().strictness);
    const editor::Command c =
        remove ? editor::Command{TowerTool::remove_command(cell)} : editor::Command{tower_.place_command(cell)};
    return run_tool_command({.command = c, .label = remove ? "remove tower" : "place tower", .refusal = {}});
}

std::string EditorShell::tower_refusal(render::Point cell, bool remove) const {
    // The town builds high-rises only on flat cells (city-and-market.md 1.3); the format allows more (expert mode).
    if (remove || expert_ || !doc_ || !sim::transport::MapLayers::inside(cell.x, cell.y) ||
        editor::flat_cell(doc_->map(), cell.x, cell.y)) {
        return {};
    }
    return surface_refusal_text(editor::SurfaceRefusal::not_flat, {}, lang_);
}

bool EditorShell::super_project_click(render::Point cell, bool remove) {
    if (!doc_ || tool_ != Tool::super_project) {
        return false;
    }
    const std::vector<editor::Command> cmds = super_project_.click_commands(*doc_, cell, remove);
    if (cmds.empty()) {
        set_status(
            Str::status_refused,
            with_detail(tr(Str::hint_no_super_line, lang_),
                        "no Super Project line through this cell (rows 0..5 and 127 cannot be picked)", expert_));
        return false;
    }
    if (stroke_open_) {
        end_stroke();
    }
    begin_stroke(remove ? "clear super project" : "set super project");
    editor::Result r;
    for (const editor::Command& c : cmds) {
        r = doc_->execute(c);
        if (!r.ok()) {
            break;
        }
    }
    if (!r.ok()) {
        (void)doc_->rollback();
        stroke_open_ = false;
        stroke_cells_.clear();
        set_status(Str::status_refused, refusal(r));
        return false;
    }
    end_stroke();
    status_ = editor::to_string(cmds.back());
    return true;
}

bool EditorShell::vehicle_click(render::Point cell, bool remove) {
    if (!doc_ || tool_ != Tool::vehicle) {
        return false;
    }
    return run_tool_command(vehicle_.command(*doc_, cell, vehicle_level(cell), remove));
}

std::int32_t EditorShell::vehicle_level(render::Point cell) const {
    if (!doc_) {
        return 3;
    }
    return editor::vehicle_level(doc_->map(), {cell.x, cell.y}, working_level_);
}

bool EditorShell::run_panel_command(const editor::Command& c, const std::string& label) {
    return run_tool_command({.command = c, .label = label, .refusal = {}});
}

bool EditorShell::apply_scenario(const ScenarioEdit& edit) {
    if (!doc_ || edit.empty()) {
        return false;
    }
    if (edit.options) {
        if (const auto bad = editor::check_scenario_options(*edit.options)) {
            set_status(Str::status_refused, *bad);
            return false;
        }
    }
    if (stroke_open_) {
        end_stroke();
    }
    if (!edit.commands.empty()) {
        begin_stroke("scenario");
        for (const editor::Command& c : edit.commands) {
            const editor::Result r = doc_->execute(c);
            if (!r.ok()) {
                // All or none: the panel's values belong together (e.g. a camera and its zoom).
                (void)doc_->rollback();
                stroke_open_ = false;
                stroke_cells_.clear();
                set_status(Str::status_refused, r.message);
                return false;
            }
        }
        end_stroke();
    }
    if (edit.options) {
        doc_->set_map_info(editor::scenario_options_to_json(doc_->map_info(), *edit.options));
    }
    status_ =
        std::format("scenario: {} change(s){}", edit.commands.size(), edit.options ? ", remake-only options" : "");
    return true;
}

void EditorShell::end_stroke() {
    terrain_.finish();
    if (!doc_ || !stroke_open_) {
        return;
    }
    stroke_open_ = false;
    const bool changed = doc_->commit();
    OA4_LOG_DEBUG("editor.ui", "stroke ends: {} cells, {} undo steps now", stroke_cells_.size(),
                  doc_->history().cursor());
    static_cast<void>(changed);
    stroke_cells_.clear();
}

bool EditorShell::undo() {
    if (!doc_ || stroke_open_ || !doc_->undo()) {
        return false;
    }
    OA4_LOG_DEBUG("editor.ui", "undo -> step {}", doc_->history().cursor());
    return true;
}

bool EditorShell::redo() {
    if (!doc_ || stroke_open_ || !doc_->redo()) {
        return false;
    }
    OA4_LOG_DEBUG("editor.ui", "redo -> step {}", doc_->history().cursor());
    return true;
}

// --- view state -------------------------------------------------------------------------------------------------

void EditorShell::set_tool(Tool tool) {
    if (!tool_info(tool).available) {
        return;
    }
    if (stroke_open_) {
        end_stroke();
    }
    drag_start_.reset();
    focus_catalogue_ = expert_ && tool == Tool::ground && tool_ != Tool::ground;
    tool_ = tool;
    OA4_LOG_DEBUG("editor.ui", "tool {}", tr(tool_info(tool).name, Lang::en));
}

void EditorShell::set_working_level(std::optional<std::int32_t> level) {
    if (level) {
        level = std::clamp(*level, 0, render::kMaxPickLevel);
    }
    working_level_ = level;
}

void EditorShell::set_brush(std::int32_t size) {
    brush_ = std::clamp(size, 1, kMaxBrush);
}

void EditorShell::set_markers(std::vector<Marker> markers) {
    markers_ = std::move(markers);
    marker_cells_.clear();
    for (const Marker& m : markers_) {
        marker_cells_.push_back(m.cell);
    }
}

bool EditorShell::key_press(const Chord& chord) {
    const std::optional<Shortcut> s = shortcut(chord, tool_);
    if (!s) {
        return false;
    }
    if (s->legacy) {
        OA4_LOG_DEBUG("editor.ui", "old editor key used (code {:#x}); the game's keys are E / Q for the level",
                      chord.key);
    }
    apply(*s);
    return true;
}

void EditorShell::wheel(int direction, Modifiers mods) {
    if (direction == 0) {
        return;
    }
    const WheelUse use = wheel_use(mods);
    if (use == WheelUse::zoom &&
        ((tool_ == Tool::station && transport_.rotate(direction)) || transport_.rotate_slope(tool_, direction))) {
        return;  // #65, #71: the tool turns its station / bus stop or slope with the wheel
    }
    if (use == WheelUse::zoom) {
        view_.set_zoom(direction > 0 ? 1 : 2);
        OA4_LOG_DEBUG("editor.ui", "wheel zoom {}", view_.zoom());
        return;
    }
    if (use == WheelUse::legacy_level) {
        OA4_LOG_DEBUG("editor.ui", "old editor key used: Ctrl + wheel; the game's key is Alt + wheel");
    }
    run_action(direction > 0 ? Action::level_up : Action::level_down);
}

namespace {

app::Language key_language(Lang lang) noexcept {
    return lang == Lang::de ? app::Language::de : app::Language::en;
}

}  // namespace

std::string EditorShell::tool_tooltip(Tool tool) const {
    const ToolInfo& info = tool_info(tool);
    if (!info.available) {
        return t(Str::tool_later);
    }
    static constexpr std::array<app::KeyAction, 12> keys{
        app::KeyAction::editor_tool_select,        app::KeyAction::editor_tool_height,
        app::KeyAction::editor_tool_ground,        app::KeyAction::editor_tool_building,
        app::KeyAction::editor_tool_tower,         app::KeyAction::editor_tool_rail,
        app::KeyAction::editor_tool_road,          app::KeyAction::editor_tool_station,
        app::KeyAction::editor_tool_demolish,      app::KeyAction::editor_tool_vehicle,
        app::KeyAction::editor_tool_super_project, app::KeyAction::editor_tool_scenario};
    const auto index = static_cast<std::size_t>(tool);
    const auto text = static_cast<Str>(static_cast<std::size_t>(Str::tip_tool_select) + index);
    return std::format("{}\n{}\n{}: {}", t(info.name), t(text), t(Str::tip_key),
                       app::key_label(keys.at(index), key_language(lang_)));
}

std::string EditorShell::level_tooltip() const {
    const app::Language l = key_language(lang_);
    return std::format("{} ({} / {}, {})", t(Str::working_level), app::key_label(app::KeyAction::editor_level_up, l),
                       app::key_label(app::KeyAction::editor_level_down, l),
                       app::key_label(app::KeyAction::editor_level_wheel, l));
}

std::string EditorShell::brush_tooltip() const {
    const app::Language l = key_language(lang_);
    return std::format("{} ({} / {})", t(Str::brush_size), app::key_label(app::KeyAction::editor_brush_smaller, l),
                       app::key_label(app::KeyAction::editor_brush_larger, l));
}

void EditorShell::apply(const Shortcut& s) {
    switch (s.action) {
        case Action::select_tool:
            // R in the rail tool's slope mode turns the slope (#71 item 14); elsewhere it chooses the tool.
            if (s.tool == Tool::rail && tool_ == Tool::rail && transport_.rotate_slope(tool_, 1)) {
                return;
            }
            set_tool(s.tool);
            return;
        default:
            request(s.action);
            return;
    }
}

void EditorShell::request(Action action) {
    const bool replaces = action == Action::new_blank || action == Action::new_generated || action == Action::open;
    if (replaces && doc_ && doc_->dirty()) {
        pending_ = action;
        return;
    }
    run_action(action);
}

void EditorShell::request_exit() {
    exit_stage_ = doc_ && doc_->dirty() ? ExitStage::save : ExitStage::target;
    if (exit_stage_ == ExitStage::target && !config_.can_return_to_title) {
        exit_to(false);
    }
}

void EditorShell::exit_save(bool save_first) {
    if (exit_stage_ != ExitStage::save) {
        return;
    }
    if (save_first && (!save() || (doc_ && doc_->dirty()))) {
        exit_stage_ = ExitStage::none;  // Save as dialog opened or the save failed: the player decides again
        return;
    }
    exit_stage_ = ExitStage::target;
    if (!config_.can_return_to_title) {
        exit_to(false);
    }
}

void EditorShell::exit_to(bool title) {
    exit_stage_ = ExitStage::none;
    to_title_ = title && config_.can_return_to_title;
    quit_ = true;
    OA4_LOG_INFO("editor.ui", "leaving the editor: {}", to_title_ ? "main menu" : "program");
}

void EditorShell::run_action(Action action) {
    switch (action) {
        case Action::undo:
            undo();
            break;
        case Action::redo:
            redo();
            break;
        case Action::save:
            save();
            break;
        case Action::save_as:
            save_dialog_ = doc_ != nullptr;
            break;
        case Action::open:
            open_dialog_ = true;
            break;
        case Action::new_blank:
            new_blank();
            break;
        case Action::new_generated:
            generate_.open();
            break;
        case Action::toggle_half_size:
            view_.set_zoom(view_.zoom() == 1 ? 2 : 1);
            break;
        case Action::toggle_rotated:
            view_.set_rotated(!view_.rotated());
            break;
        case Action::toggle_mesh:
            view_state_.mesh = view_state_.mesh == 0 ? 4 : 0;
            picture_dirty_ = true;
            break;
        case Action::cut_down:
            view_.set_deepest_level(view_.deepest_level() - 1);
            break;
        case Action::cut_up:
            view_.set_deepest_level(view_.deepest_level() + 1);
            break;
        case Action::toggle_overlays:
            overlays_.enabled = !overlays_.enabled;
            break;
        case Action::toggle_grid:
            overlays_.grid = !overlays_.grid;
            break;
        case Action::level_up:  // #341: surface < 0 .. 15, no wrap (the surface is the lowest step)
            set_working_level(working_level_
                                  ? std::optional<std::int32_t>{std::min(*working_level_ + 1, render::kMaxPickLevel)}
                                  : std::optional<std::int32_t>{0});
            break;
        case Action::level_down:
            set_working_level(working_level_ && *working_level_ > 0 ? std::optional<std::int32_t>{*working_level_ - 1}
                                                                    : std::nullopt);
            break;
        case Action::brush_smaller:
            set_brush(brush_ - 1);
            break;
        case Action::brush_larger:
            set_brush(brush_ + 1);
            break;
        case Action::cancel:
            if (stroke_open_ && doc_) {
                stroke_open_ = false;
                doc_->rollback();
                stroke_cells_.clear();
                terrain_.finish();
                OA4_LOG_DEBUG("editor.ui", "stroke cancelled");
            }
            drag_start_.reset();
            selection_.reset();
            break;
        case Action::toggle_expert:
            set_expert(!expert_);
            break;
        case Action::toggle_help:
            help_open_ = !help_open_;
            break;
        case Action::rotate:
        case Action::rotate_back:
            if (tool_ == Tool::station) {
                (void)transport_.rotate(action == Action::rotate ? 1 : -1);
            }
            break;
        case Action::select_tool:
        case Action::none:
            break;
    }
}

void EditorShell::set_status(Str what, const std::string& detail) {
    status_ = detail.empty() ? std::string{t(what)} : std::format("{}: {}", t(what), detail);
}

// --- picture ----------------------------------------------------------------------------------------------------

void EditorShell::set_canvas(render::Size size) {
    if (canvas_.size() == size) {
        return;
    }
    canvas_.resize(size);
    view_.set_area({0, 0, size.w, size.h});
    picture_dirty_ = true;
}

void EditorShell::render_map() {
    ghost_->lift(canvas_);  // ghost pixels never stay under a redraw
    draw_picture();
    update_ghost();
    ghost_->paint(canvas_);
}

const EditorShell::BuildPreview& EditorShell::building_preview(render::Point cell) const {
    const std::vector<editor::Command> cmds =
        editor::paint_commands(catalogue_.building_brush(), doc_->map(), cell.x, cell.y, std::nullopt);
    std::string key = std::format("{}|{}{}", doc_->state_hash(), expert_, static_cast<int>(lang_));
    for (const editor::Command& c : cmds) {
        key += '|' + editor::to_string(c);
    }
    if (key == build_preview_.key) {
        return build_preview_;
    }
    build_preview_ = {.key = key, .command = {}, .ok = false, .reason = {}};
    if (cmds.empty()) {
        return build_preview_;
    }
    build_preview_.command = cmds.front();
    const editor::CommandPreview p = doc_->try_command(cmds.front());
    build_preview_.ok = p.result.ok();
    if (!p.result.ok()) {
        build_preview_.reason = refusal(p.result);
    }
    return build_preview_;
}

std::string EditorShell::pointer_reason() const {
    if (!doc_ || !cursor_ || !overlays_.enabled) {
        return {};
    }
    const render::Point at = *cursor_;
    if (const std::optional<editor::Surface> s = painted_surface()) {
        const editor::SurfacePlan p = surface_plan(at, *s);
        return p.ok() ? std::string{} : surface_reason(p, at);
    }
    switch (tool_) {
        case Tool::height: {
            const TerrainPreview& p = terrain_.preview(*doc_, at, brush_ - 1);
            if (!p.blocked.empty()) {
                return with_detail(tr(Str::hint_terrain_blocked, lang_), p.message, expert_);
            }
            return {};
        }
        case Tool::building: {
            const BuildPreview& bp = building_preview(at);
            return bp.ok ? std::string{} : bp.reason;
        }
        case Tool::tower: {
            if (std::string why = tower_refusal(at, false); !why.empty()) {
                return why;
            }
            TowerTool t = tower_;
            t.apply_rules(doc_->city(), transport_.settings().strictness);
            const editor::Command c{t.place_command(at)};
            const std::string key =
                std::format("{}|{}|{}{}", doc_->state_hash(), editor::to_string(c), expert_, static_cast<int>(lang_));
            if (key != tower_reason_key_) {
                const editor::CommandPreview p = doc_->try_command(c);
                tower_reason_key_ = key;
                tower_reason_ = p.result.ok() ? std::string{} : refusal(p.result);
            }
            return tower_reason_;
        }
        case Tool::vehicle: {
            const TransportPreview& p = vehicle_.preview(*doc_, at, vehicle_level(at), false);
            return p.ok ? std::string{} : TransportTool::reason(p, lang_, expert_);
        }
        case Tool::super_project: {
            const SuperProjectPreview p = super_project_.preview(*doc_, at);
            if (!p.blocked.empty()) {
                return with_detail(tr(Str::hint_line_blocked, lang_), std::format("{} blocked cells", p.blocked.size()),
                                   expert_);
            }
            return {};
        }
        default:
            break;
    }
    if (is_transport_tool()) {
        const render::Point start = drag_start_.value_or(at);
        const render::Point end = transport_.drags(tool_) ? at : start;
        const TransportPreview& p =
            transport_.preview(*doc_, tool_, start, end, transport_level(start), drag_start_ ? drag_remove_ : false);
        return TransportTool::reason(p, lang_, expert_);
    }
    return {};
}

void EditorShell::update_ghost() {
    if (doc_ && cursor_ && overlays_.enabled && tool_ == Tool::building) {
        const BuildPreview& bp = building_preview(*cursor_);
        if (!bp.ok || !bp.command) {
            ghost_->clear();
            return;
        }
        const render::MapViewport vp = view_.viewport();
        const render::Rect area = view_.area();
        ghost_->plan(std::format("{}|{} {} {} {} {} {} {}", bp.key, vp.cell_x, vp.cell_y, vp.zoom, area.x, area.y,
                                 area.w, area.h),
                     *doc_, *bp.command, false, vp, area,
                     [this](render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& v) {
                         draw_map_picture(*renderer_, fb, map, v, view_state_);
                     });
        return;
    }
    if (!doc_ || !cursor_ || !overlays_.enabled || !is_transport_tool()) {
        ghost_->clear();
        return;
    }
    const render::Point start = drag_start_.value_or(*cursor_);
    const render::Point end = transport_.drags(tool_) ? *cursor_ : start;
    const bool remove = drag_start_ ? drag_remove_ : false;
    const TransportPreview& p = transport_.preview(*doc_, tool_, start, end, transport_level(start), remove);
    if (!p.ok || !p.command) {
        ghost_->clear();
        return;
    }
    const render::MapViewport vp = view_.viewport();
    const render::Rect area = view_.area();
    const std::string key =
        std::format("{}|{}|{} {} {} {} {} {} {} {} {}", doc_->state_hash(), editor::to_string(*p.command), remove,
                    vp.cell_x, vp.cell_y, vp.zoom, vp.deepest_level, area.x, area.y, area.w, area.h);
    const bool removing = remove || tool_ == Tool::demolish;
    ghost_->plan(key, *doc_, *p.command, removing, vp, area,
                 [this](render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& v) {
                     draw_map_picture(*renderer_, fb, map, v, view_state_);
                 });
}

void EditorShell::draw_picture() {
    if (!doc_) {
        if (picture_dirty_) {
            canvas_.fill(0);
            picture_dirty_ = false;
        }
        return;
    }
    if (!map_ || drawn_hash_ != doc_->state_hash()) {
        map_ = map_data(*doc_);
        drawn_hash_ = doc_->state_hash();
        picture_dirty_ = true;
    }
    const render::MapViewport vp = view_.viewport();
    if (!picture_dirty_ && same_view(vp, drawn_view_)) {
        return;
    }
    OA4_LOG_SCOPE("EditorShell::render_map", "camera=({}, {}) zoom={} D={} rotated={}", view_.camera().cell_x,
                  view_.camera().cell_y, view_.zoom(), view_.deepest_level(), view_.rotated());
    canvas_.fill(0);
    draw_map_picture(*renderer_, canvas_, *map_, vp, view_state_);
    drawn_view_ = vp;
    picture_dirty_ = false;
}

std::vector<OverlayShape> EditorShell::overlay_shapes() const {
    if (!doc_) {
        return {};
    }
    const OverlayInput in{.cursor = cursor_,
                          .selection = selection_,
                          .brush = brush_,
                          // the terrain tool draws its own preview below
                          .show_brush = tool_ != Tool::height && uses_brush(),
                          .markers = marker_cells_,
                          .working_level = working_level_};
    std::vector<OverlayShape> out = build_overlays(view_.viewport(), doc_->map().mh, overlays_, in);
    if (const std::optional<editor::Surface> s = painted_surface();
        s && cursor_ && overlays_.enabled && overlays_.brush) {
        // Ground types and town houses: the brush cells that refuse (slope, building, track) in the marker colour.
        for (const render::Point c : brush_cells(*cursor_, brush_)) {
            if (sim::transport::MapLayers::inside(c.x, c.y) && !surface_plan(c, *s).ok()) {
                out.push_back({.kind = OverlayKind::marker,
                               .diamond = render::cell_diamond(view_.viewport(), doc_->map().mh, c, std::nullopt)});
            }
        }
    }
    if (tool_ == Tool::height && cursor_ && overlays_.enabled && overlays_.brush) {
        // The terrain brush preview: brush cells, cells the propagation moves too (grid style), blocked cells (marker).
        const TerrainPreview& p = terrain_.preview(*doc_, *cursor_, brush_ - 1);
        const auto add = [&](OverlayKind kind, const std::vector<render::Point>& cells) {
            for (const render::Point c : cells) {
                out.push_back({.kind = kind,
                               .diamond = render::cell_diamond(view_.viewport(), doc_->map().mh, c, working_level_)});
            }
        };
        add(OverlayKind::brush, p.brush);
        add(OverlayKind::grid, p.follow);
        add(OverlayKind::marker, p.blocked);
    }
    if (is_transport_tool() && cursor_ && overlays_.enabled && overlays_.brush) {
        // The dry run of the tool: the cells it changes (brush colour), or the start cell in the marker colour when
        // the game's rules refuse it.
        const render::Point start = drag_start_.value_or(*cursor_);
        const render::Point end = transport_.drags(tool_) ? *cursor_ : start;
        const TransportPreview& p =
            transport_.preview(*doc_, tool_, start, end, transport_level(start), drag_start_ ? drag_remove_ : false);
        const auto diamond = [&](render::Point c) {
            return render::cell_diamond(view_.viewport(), doc_->map().mh, c, working_level_);
        };
        for (const render::Point c : p.cells) {
            out.push_back({.kind = p.ok ? OverlayKind::brush : OverlayKind::marker, .diamond = diamond(c)});
        }
        if (!p.ok || p.cells.empty()) {
            out.push_back({.kind = p.ok ? OverlayKind::selection : OverlayKind::marker, .diamond = diamond(start)});
        }
    }
    if (tool_ == Tool::building && cursor_ && overlays_.enabled && overlays_.brush) {
        // The ghost shows an accepted building; a refused one marks the pointer's cell (the reason is at the pointer).
        if (!building_preview(*cursor_).ok) {
            out.push_back({.kind = OverlayKind::marker,
                           .diamond = render::cell_diamond(view_.viewport(), doc_->map().mh, *cursor_, std::nullopt)});
        }
    }
    if (tool_ == Tool::tower && !tower_.town_surface() && cursor_ && overlays_.enabled && overlays_.brush) {
        // A high-rise: the pointer's cell, red when it would be refused.
        out.push_back({.kind = pointer_reason().empty() ? OverlayKind::brush : OverlayKind::marker,
                       .diamond = render::cell_diamond(view_.viewport(), doc_->map().mh, *cursor_, std::nullopt)});
    }
    if (tool_ == Tool::super_project && cursor_ && overlays_.enabled && overlays_.brush) {
        // SP.4 ghost line: the line a click would set, on its track level; cells that fail the level rule in the
        // marker colour, cells where the build step would wait in the selection colour.
        const SuperProjectPreview p = super_project_.preview(*doc_, *cursor_);
        const auto add = [&](OverlayKind kind, const std::vector<render::Point>& cells) {
            for (const render::Point c : cells) {
                out.push_back({.kind = kind,
                               .diamond = render::cell_diamond(view_.viewport(), doc_->map().mh, c, p.track_level)});
            }
        };
        add(OverlayKind::brush, p.free);
        add(OverlayKind::selection, p.stall);
        add(OverlayKind::marker, p.blocked);
    }
    if (tool_ == Tool::vehicle && cursor_ && overlays_.enabled && overlays_.brush) {
        // The dry run of the click: the clicked cell (brush colour, or the marker colour when refused) and the selected
        // vehicle's cars (selection colour).
        const TransportPreview& p = vehicle_.preview(*doc_, *cursor_, vehicle_level(*cursor_), false);
        for (std::size_t i = 0; i < p.cells.size(); ++i) {
            const OverlayKind kind = i > 0 ? OverlayKind::selection : (p.ok ? OverlayKind::brush : OverlayKind::marker);
            out.push_back(
                {.kind = kind,
                 .diamond = render::cell_diamond(view_.viewport(), doc_->map().mh, p.cells[i], working_level_)});
        }
    }
    return out;
}

void EditorShell::autosave_tick(std::chrono::steady_clock::time_point now) {
    if (autosaver_ && doc_ && !stroke_open_) {
        autosaver_->maybe_save(*doc_, now);
    }
}

std::vector<std::pair<std::string, std::string>> EditorShell::crash_info() const {
    std::vector<std::pair<std::string, std::string>> out{
        {"editor.tool", tr(tool_info(tool_).name, Lang::en)},
        {"editor.mode", expert_ ? "expert" : "simple"},
        {"editor.strictness", std::string{editor::strictness_name(transport_.settings().strictness)}},
        {"editor.folder", folder_.empty() ? std::string{"(new)"} : log::path_str(folder_)},
        {"editor.read_only", read_only_ ? "yes" : "no"},
        {"editor.view", std::format("camera ({}, {}) zoom {} D {} rotated {} level {}", view_.camera().cell_x,
                                    view_.camera().cell_y, view_.zoom(), view_.deepest_level(), view_.rotated(),
                                    working_level_ ? std::to_string(*working_level_) : std::string{"surface"})}};
    if (doc_) {
        auto more = doc_->crash_info();
        out.insert(out.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    }
    return out;
}

// --- ImGui ------------------------------------------------------------------------------------------------------

namespace {

constexpr const char* kToolsId = "###tools";
constexpr const char* kInspectorId = "###inspector";
constexpr const char* kCatalogueId = "###catalogue";
constexpr const char* kValidationId = "###validation";
constexpr const char* kHistoryId = "###history";

std::string title(const char* text, const char* id) {
    return std::string{text} + id;
}

// #308: AlwaysAutoResize sizes a popup to its content only, so a short body cut the title off. The title (and the
// window padding around it) is the window's minimum width.
bool begin_modal(const char* text, const char* id) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float min_w = ImGui::CalcTextSize(text).x + 2.0F * style.WindowPadding.x + 2.0F * style.FramePadding.x;
    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, 0.0F), ImVec2(FLT_MAX, FLT_MAX));
    return ImGui::BeginPopupModal(title(text, id).c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize);
}

// A question that wraps at about 32 characters of font height instead of making the dialog as wide as one line.
void dialog_message(const char* text) {
    const float wrap = std::min(ImGui::CalcTextSize(text).x + 1.0F, 32.0F * ImGui::GetFontSize());
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
}

// Canvas pixel <-> ImGui point (ImGui works in points, the presentation in window pixels).
ImVec2 to_points(const render::Presentation& where, render::Point canvas) {
    const ImVec2 s = ImGui::GetIO().DisplayFramebufferScale;
    if (where.curvature > 0.0F) {  // overlays follow the barrel warp the picture is drawn with (#442)
        const render::Point w = render::logical_to_window(where, canvas);
        return {static_cast<float>(w.x) / std::max(s.x, 1e-3F), static_cast<float>(w.y) / std::max(s.y, 1e-3F)};
    }
    const float scale = static_cast<float>(std::max(where.scale, 1));
    return {(static_cast<float>(where.dest.x) + static_cast<float>(canvas.x) * scale) / std::max(s.x, 1e-3F),
            (static_cast<float>(where.dest.y) + static_cast<float>(canvas.y) * scale) / std::max(s.y, 1e-3F)};
}

render::Point to_canvas(const render::Presentation& where, ImVec2 points) {
    const ImVec2 s = ImGui::GetIO().DisplayFramebufferScale;
    const auto px = render::Point{static_cast<std::int32_t>(std::floor(points.x * s.x)),
                                  static_cast<std::int32_t>(std::floor(points.y * s.y))};
    return render::window_to_logical(where, px);
}

ImU32 colour(OverlayKind kind) {
    switch (kind) {
        case OverlayKind::grid:
            return IM_COL32(255, 255, 255, 60);
        case OverlayKind::brush:
            return IM_COL32(255, 200, 40, 200);
        case OverlayKind::cursor:
            return IM_COL32(255, 255, 255, 255);
        case OverlayKind::marker:
            return IM_COL32(255, 60, 60, 230);
        case OverlayKind::selection:
            return IM_COL32(80, 200, 255, 255);
    }
    return IM_COL32_WHITE;
}

std::optional<std::uint16_t> chord_key(ImGuiKey key) {
    if (key >= ImGuiKey_A && key <= ImGuiKey_Z) {
        return static_cast<std::uint16_t>('A' + (key - ImGuiKey_A));
    }
    if (key >= ImGuiKey_0 && key <= ImGuiKey_9) {  // a rebound key can be a digit
        return static_cast<std::uint16_t>('0' + (key - ImGuiKey_0));
    }
    switch (key) {
        case ImGuiKey_F1:
            return Chord::f1;
        case ImGuiKey_F2:
            return Chord::f2;
        case ImGuiKey_F5:
            return Chord::f5;
        case ImGuiKey_F6:
            return Chord::f6;
        case ImGuiKey_F7:
            return Chord::f7;
        case ImGuiKey_F8:
            return Chord::f8;
        case ImGuiKey_F9:
            return Chord::f9;
        case ImGuiKey_PageUp:
            return Chord::page_up;
        case ImGuiKey_PageDown:
            return Chord::page_down;
        case ImGuiKey_Escape:
            return Chord::escape;
        case ImGuiKey_LeftBracket:
            return Chord::left_bracket;
        case ImGuiKey_RightBracket:
            return Chord::right_bracket;
        default:
            return std::nullopt;
    }
}

}  // namespace

void EditorShell::set_ui_scale(int setting) {
    const int clamped = clamp_ui_scale(setting);
    if (clamped == ui_scale_) {
        return;
    }
    OA4_LOG_INFO("editor.ui", "UI scale {} -> {} (applied {} %)", ui_scale_, clamped,
                 resolve_ui_scale(clamped, display_scale_, display_height_));
    ui_scale_ = clamped;
    if (config_.on_ui_scale_changed) {
        config_.on_ui_scale_changed(ui_scale_);
    }
}

void EditorShell::step_ui_scale(int direction) {
    set_ui_scale(oa4::editor_ui::step_ui_scale(ui_scale_percent(), direction));
}

int EditorShell::ui_scale_percent() const noexcept {
    return resolve_ui_scale(ui_scale_, display_scale_, display_height_);
}

void EditorShell::frame(const render::Presentation& where) {
    // The game's look of a disabled element (#209): 30 % of the normal one (ImGui's default is 60 %).
    ImGui::GetStyle().DisabledAlpha = static_cast<float>(ui::kDisabledOpacity);
    set_canvas(where.logical);
    if (thumbs_) {
        thumbs_->new_frame();
    }
    ui_menu();
    ui_dockspace();
    if (focus_panel_ != nullptr) {
        ImGui::SetWindowFocus(focus_panel_);
        focus_panel_ = nullptr;
    }
    ui_tools();
    ui_inspector();
    ui_catalogue();
    ui_validation();
    ui_history();
    ui_dialogs();
    ui_help();
    ui_shortcuts();
    ui_map_input(where);
    render_map();
    ui_overlays(where);
}

bool EditorShell::focus_panel(std::string_view panel) {
    const std::array<std::pair<std::string_view, const char*>, 5> panels{{{"tools", kToolsId},
                                                                          {"inspector", kInspectorId},
                                                                          {"catalogue", kCatalogueId},
                                                                          {"validation", kValidationId},
                                                                          {"history", kHistoryId}}};
    for (const auto& [name, id] : panels) {
        if (name == panel) {
            focus_panel_ = id;
            return true;
        }
    }
    return false;
}

DockMinimum EditorShell::dock_minimum() const {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float k = static_cast<float>(std::clamp(ui_scale_percent(), kUiScaleMin, kUiScaleMax)) / 100.0F;
    const auto width = [](const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x; };
    const float chrome = 2.0F * st.WindowPadding.x + st.ScrollbarSize;
    // Tools panel: the longest tool row and the undo/redo toolbar with its count (text metrics, not a fixed width).
    float widest = 0.0F;
    for (const ToolInfo& info : tools()) {
        widest = std::max(widest, width(std::format("{} ({})", t(info.name), info.key)));
    }
    const float bar = width(t(Str::edit_undo)) + width(t(Str::edit_redo)) + 4.0F * st.FramePadding.x + st.ItemSpacing.x;
    // Bottom panels: a header line, the toolbar rows and a few finding rows.
    const float row = ImGui::GetFrameHeightWithSpacing();
    // Findings read about 48 characters per row before they wrap into the next line of the panel.
    const float right = 48.0F * width("n");
    return {.left = std::max(kDockLeftPoints * k, std::max(widest, bar) + chrome),
            .right = std::max(kDockRightPoints * k, right + chrome),
            .bottom = std::max(kDockBottomPoints * k, 7.0F * row + 2.0F * st.WindowPadding.y)};
}

bool EditorShell::fix_next() {
    const std::vector<editor::Finding>& list = findings();
    std::vector<std::size_t> order;
    for (const editor::Severity s : {editor::Severity::error, editor::Severity::warning, editor::Severity::info}) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].severity == s && list[i].has_cell()) {
                order.push_back(i);
            }
        }
    }
    if (order.empty()) {
        return false;
    }
    const editor::Finding& f = list[order[fix_cursor_ % order.size()]];
    fix_cursor_ = (fix_cursor_ + 1) % order.size();
    selection_ = render::Point{f.x, f.y};
    view_.centre_on(*selection_);
    status_ = std::format("[{}] {}", f.rule, f.message);
    return true;
}

void EditorShell::ui_dockspace() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    dock_id_ = ImHashStr("oa4-editor-dock");
    const int scale = ui_scale_percent();
    if (scale != layout_scale_ || dock_size_changed(layout_w_, layout_h_, vp->WorkSize.x, vp->WorkSize.y)) {
        reset_layout_ = true;  // the panel sizes follow the scale (#238) and the window size (#242)
    }
    if (!layout_built_ || reset_layout_ || ImGui::DockBuilderGetNode(dock_id_) == nullptr) {
        layout_scale_ = scale;
        layout_w_ = vp->WorkSize.x;
        layout_h_ = vp->WorkSize.y;
        layout_built_ = true;
        reset_layout_ = false;
        ImGui::DockBuilderRemoveNode(dock_id_);
        ImGui::DockBuilderAddNode(dock_id_, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodePos(dock_id_, vp->WorkPos);
        ImGui::DockBuilderSetNodeSize(dock_id_, vp->WorkSize);
        ImGuiID centre = dock_id_;
        const DockFractions share = dock_fractions_px(vp->WorkSize.x, vp->WorkSize.y, dock_minimum());
        const ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, share.left, nullptr, &centre);
        const ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, share.right, nullptr, &centre);
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, share.bottom, nullptr, &centre);
        ImGuiID right_top = right;
        const ImGuiID right_bottom = ImGui::DockBuilderSplitNode(right_top, ImGuiDir_Down, 0.45F, nullptr, &right_top);
        ImGuiID bottom_left = bottom;
        const ImGuiID bottom_right =
            ImGui::DockBuilderSplitNode(bottom_left, ImGuiDir_Right, 0.4F, nullptr, &bottom_left);
        ImGui::DockBuilderDockWindow(kToolsId, left);
        ImGui::DockBuilderDockWindow(kInspectorId, right_top);
        ImGui::DockBuilderDockWindow(kCatalogueId, right_bottom);
        ImGui::DockBuilderDockWindow(kValidationId, bottom_left);
        ImGui::DockBuilderDockWindow(kHistoryId, bottom_right);
        ImGui::DockBuilderFinish(dock_id_);
        OA4_LOG_DEBUG("editor.ui", "dock layout built ({:.0f} x {:.0f} points)", vp->WorkSize.x, vp->WorkSize.y);
    }
    ImGui::DockSpaceOverViewport(dock_id_, vp, ImGuiDockNodeFlags_PassthruCentralNode);
}

void EditorShell::ui_menu() {
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    const bool has_doc = doc_ != nullptr;
    if (ImGui::BeginMenu(title(t(Str::menu_file), "###file").c_str())) {
        if (ImGui::MenuItem(t(Str::file_new_blank), key_text(app::KeyAction::editor_new).c_str())) {
            request(Action::new_blank);
        }
        if (ImGui::MenuItem(pick_text(tt::generate::kMenu, lang_))) {
            request(Action::new_generated);
        }
        if (ImGui::MenuItem(t(Str::file_new_cleared), nullptr, false, has_doc)) {
            new_cleared_copy();
        }
        if (ImGui::MenuItem(t(Str::file_open), key_text(app::KeyAction::editor_open).c_str())) {
            request(Action::open);
        }
        ImGui::Separator();
        if (ImGui::MenuItem(t(Str::file_save), key_text(app::KeyAction::editor_save).c_str(), false, has_doc)) {
            save();
        }
        if (ImGui::MenuItem(t(Str::file_save_as), key_text(app::KeyAction::editor_save_as).c_str(), false, has_doc)) {
            save_dialog_ = true;
        }
        if (ImGui::BeginMenu(t(Str::menu_export), has_doc)) {
            const std::array<Str, 4> items{Str::export_map, Str::export_save, Str::export_package, Str::export_dosbox};
            for (std::size_t i = 0; i < items.size(); ++i) {
                // E5: packaging is not offered for maps derived from an original map (the export refuses it too).
                const bool enabled = items[i] != Str::export_package || !doc_->provenance().derived_from_original();
                if (ImGui::MenuItem(t(items[i]), nullptr, false, enabled)) {
                    export_dialog_ = static_cast<int>(i) + 1;
                }
                if (!enabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s", t(Str::export_local_only));
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(t(Str::file_quit))) {
            request_exit();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(title(t(Str::menu_edit), "###edit").c_str())) {
        if (ImGui::MenuItem(t(Str::edit_undo), key_text(app::KeyAction::editor_undo).c_str(), false,
                            has_doc && doc_->can_undo())) {
            undo();
        }
        if (ImGui::MenuItem(t(Str::edit_redo), key_text(app::KeyAction::editor_redo).c_str(), false,
                            has_doc && doc_->can_redo())) {
            redo();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(title(t(Str::menu_view), "###view").c_str())) {
        if (ImGui::MenuItem(t(Str::view_half_size), key_text(app::KeyAction::editor_half_size).c_str(),
                            view_.zoom() == 2)) {
            run_action(Action::toggle_half_size);
        }
        if (ImGui::MenuItem(t(Str::view_rotated), key_text(app::KeyAction::editor_rotated).c_str(), view_.rotated())) {
            run_action(Action::toggle_rotated);
        }
        if (ImGui::MenuItem(t(Str::view_mesh), key_text(app::KeyAction::editor_mesh).c_str(), view_state_.mesh != 0)) {
            run_action(Action::toggle_mesh);
        }
        int d = view_.deepest_level();
        if (ImGui::SliderInt(t(Str::view_cut_level), &d, 0, 15)) {
            view_.set_deepest_level(d);
        }
        ImGui::Separator();
        ImGui::MenuItem(t(Str::view_overlays), key_text(app::KeyAction::editor_overlays).c_str(), &overlays_.enabled);
        ImGui::MenuItem(t(Str::view_grid), key_text(app::KeyAction::editor_grid).c_str(), &overlays_.grid,
                        overlays_.enabled);
        ImGui::MenuItem(t(Str::view_cursor), nullptr, &overlays_.cursor, overlays_.enabled);
        ImGui::MenuItem(t(Str::view_brush), nullptr, &overlays_.brush, overlays_.enabled);
        ImGui::MenuItem(t(Str::view_markers), nullptr, &overlays_.markers, overlays_.enabled);
        ImGui::Separator();
        if (ImGui::MenuItem(t(Str::view_expert), key_text(app::KeyAction::editor_expert).c_str(), expert_)) {
            set_expert(!expert_);
        }
        ImGui::Separator();
        if (ImGui::MenuItem(t(Str::view_reset_layout))) {
            reset_layout_ = true;
        }
        if (ImGui::BeginMenu(t(Str::view_ui_scale))) {
            if (ImGui::MenuItem(t(Str::view_ui_scale_auto), "Ctrl+0", ui_scale_ == kUiScaleAuto)) {
                set_ui_scale(kUiScaleAuto);
            }
            for (const int p : kUiScalePresets) {
                if (ImGui::MenuItem(std::format("{} %", p).c_str(), nullptr, ui_scale_ == p)) {
                    set_ui_scale(p);
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(t(Str::language))) {
            if (ImGui::MenuItem("Deutsch", nullptr, lang_ == Lang::de)) {
                lang_ = Lang::de;
            }
            if (ImGui::MenuItem("English", nullptr, lang_ == Lang::en)) {
                lang_ = Lang::en;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(title(t(Str::menu_help), "###help").c_str())) {
        if (ImGui::MenuItem(t(Str::help_keys_item), key_text(app::KeyAction::editor_help).c_str(), help_open_)) {
            help_open_ = !help_open_;
        }
        ImGui::EndMenu();
    }
    // Status: document, state, view.
    ImGui::Separator();
    if (has_doc) {
        ImGui::TextUnformatted(doc_->display_name().c_str());
        if (doc_->dirty()) {
            ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.3F, 1.0F), "* %s", t(Str::unsaved));
        }
        if (read_only_) {
            ImGui::TextColored(ImVec4(1.0F, 0.5F, 0.4F, 1.0F), "[%s]", t(Str::read_only));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", t(Str::read_only_hint));
            }
        } else if (doc_->provenance().derived_from_original()) {
            ImGui::TextDisabled("[%s]", t(Str::local_only));
        }
    }
    if (res_.preview) {
        ImGui::TextDisabled("[%s]", t(Str::preview_graphics));
    }
    if (expert_) {
        ImGui::TextColored(ImVec4(0.55F, 0.8F, 1.0F, 1.0F), "[%s]", t(Str::expert_badge));
    }
    if (cursor_) {
        ImGui::Text("(%d, %d)", cursor_->x, cursor_->y);
    }
    if (expert_) {
        ImGui::TextDisabled("%s %s  D=%d  zoom %d%s", t(Str::working_level),
                            working_level_ ? std::to_string(*working_level_).c_str() : t(Str::level_surface),
                            view_.deepest_level(), view_.zoom(), view_.rotated() ? "  180°" : "");
    } else if (uses_working_level(tool_) && working_level_) {
        ImGui::TextDisabled("%s %d", t(Str::working_level), *working_level_);
    }
    if (!status_.empty()) {
        // Cut at the window edge with "..." (the full text in the tooltip) instead of running off the screen (#238).
        const float room = ImGui::GetWindowWidth() - ImGui::GetCursorPosX() - ImGui::GetStyle().ItemSpacing.x;
        if (ImGui::CalcTextSize(status_.c_str()).x <= room) {
            ImGui::TextUnformatted(status_.c_str());
        } else {
            std::string cut = status_;
            while (!cut.empty() && ImGui::CalcTextSize((cut + "...").c_str()).x > room) {
                cut.pop_back();
                while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0U) == 0x80U) {
                    cut.pop_back();  // never split a UTF-8 sequence
                }
            }
            ImGui::TextUnformatted((cut + "...").c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", status_.c_str());
            }
        }
    }
    ImGui::EndMainMenuBar();
}

void EditorShell::ui_toolbar() {
    const bool has_doc = doc_ != nullptr;
    const bool can_undo = has_doc && doc_->can_undo() && !stroke_open_;
    const bool can_redo = has_doc && doc_->can_redo() && !stroke_open_;
    const auto step_tip = [&](bool can, Str what, Str none, const char* keys, std::size_t step) {
        if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            return;
        }
        if (can) {
            ImGui::SetTooltip("%s: %s (%s)", t(what), doc_->history().steps()[step].label.c_str(), keys);
        } else {
            ImGui::SetTooltip("%s (%s)", t(none), keys);
        }
    };
    ImGui::BeginDisabled(!can_undo);
    if (ImGui::Button(std::format("{}###tb_undo", t(Str::edit_undo)).c_str())) {
        undo();
    }
    ImGui::EndDisabled();
    step_tip(can_undo, Str::tip_undo, Str::tip_undo_none, key_text(app::KeyAction::editor_undo).c_str(),
             has_doc && can_undo ? doc_->history().cursor() - 1 : 0);
    ImGui::SameLine();
    ImGui::BeginDisabled(!can_redo);
    if (ImGui::Button(std::format("{}###tb_redo", t(Str::edit_redo)).c_str())) {
        redo();
    }
    ImGui::EndDisabled();
    step_tip(can_redo, Str::tip_redo, Str::tip_redo_none, key_text(app::KeyAction::editor_redo).c_str(),
             has_doc && can_redo ? doc_->history().cursor() : 0);
    if (has_doc) {
        const editor::History& h = doc_->history();
        ImGui::TextDisabled("%zu / %zu %s", h.cursor(), h.steps().size(), t(Str::history_count));
    }
    ImGui::Separator();
}

void EditorShell::ui_tools() {
    if (ImGui::Begin(title(t(Str::panel_tools), kToolsId).c_str())) {
        ui_toolbar();
        for (const ToolInfo& info : tools()) {
            ImGui::BeginDisabled(!info.available);
            const std::string label = std::format("{} ({})", t(info.name), info.key);
            if (ImGui::Selectable(label.c_str(), tool_ == info.tool)) {
                set_tool(info.tool);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", tool_tooltip(info.tool).c_str());
            }
        }
        ImGui::Separator();
        // Only the controls the tool uses (#70, proposal #71 item 11): buildings take their real footprint on the
        // ground.
        if (uses_working_level(tool_)) {
            bool surface = !working_level_;
            if (ImGui::Checkbox(t(Str::level_surface), &surface)) {
                set_working_level(surface ? std::nullopt : std::optional<std::int32_t>{3});
            }
            if (working_level_) {
                int level = *working_level_;
                if (ImGui::SliderInt(t(Str::working_level), &level, 0, render::kMaxPickLevel)) {
                    set_working_level(level);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", level_tooltip().c_str());
                }
            }
        }
        if (uses_brush()) {
            int brush = brush_;
            if (ImGui::SliderInt(t(Str::brush_size), &brush, 1, kMaxBrush)) {
                set_brush(brush);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", brush_tooltip().c_str());
            }
        }
        if (tool_ == Tool::building && doc_) {
            ImGui::Separator();
            catalogue_.draw_buildings(*doc_, lang_, transport_.settings().strictness, thumbs_.get(), expert_);
        }
        if (tool_ == Tool::ground && doc_) {
            ImGui::Separator();
            catalogue_.draw_ground(*doc_, lang_, thumbs_.get(), expert_);
        }
        if (tool_ == Tool::height) {
            ImGui::TextWrapped("%s", t(Str::tool_height_hint));
            terrain_.ui_panel(lang_, expert_);
        }
        if (tool_ == Tool::tower && doc_) {
            tower_.apply_rules(doc_->city(), transport_.settings().strictness);
        }
        if (tool_ == Tool::tower && renderer_) {
            const render::Point at = cursor_.value_or(render::Point{10, 46});
            const std::array<std::int32_t, 4> key{tower_.settings().sprite, tower_.ma(), at.x, at.y};
            if (key != tower_key_) {
                tower_key_ = key;
                try {
                    tower_parts_ = preview_tower(*renderer_, static_cast<std::uint8_t>(key[0]),
                                                 static_cast<std::uint8_t>(key[1]), at.x, at.y);
                } catch (const std::exception& e) {
                    OA4_LOG_WARN("editor.ui", "tower preview failed: {}", e.what());
                    tower_parts_.clear();
                }
            }
            tower_.ui_panel(lang_, tower_parts_, thumbs_.get(), expert_);
        }
        if (is_transport_tool()) {
            if (const auto c = transport_.ui_panel(tool_, lang_, doc_.get(), thumbs_.get(), expert_)) {
                run_panel_command(*c, std::string{editor::name(*c)});
            }
        }
        if (tool_ == Tool::vehicle) {
            if (const auto c = vehicle_.ui_panel(lang_, doc_.get())) {
                run_panel_command(*c, std::string{editor::name(*c)});
            }
        }
        if (tool_ == Tool::super_project) {
            if (const auto c = super_project_.ui_panel(lang_, doc_.get(), expert_, thumbs_.get())) {
                run_panel_command(*c, std::string{editor::name(*c)});
            }
        }
        if (tool_ == Tool::scenario) {
            const render::Point view{view_.camera().cell_x, view_.camera().cell_y};
            if (const auto e = scenario_.ui_panel(lang_, doc_.get(), view, expert_)) {
                (void)apply_scenario(*e);
            }
        }
    }
    ImGui::End();
}

std::string EditorShell::cell_text(render::Point cell) const {
    if (!doc_ || !sim::transport::MapLayers::inside(cell.x, cell.y)) {
        return {};
    }
    const editor::CellInfo info = editor::describe_cell(doc_->map(), cell.x, cell.y);
    // A high-rise of the player's company: MA bit 3 (protected, with its subsidiary entry).
    const bool owned = info.kind == editor::CellKind::tower &&
                       (doc_->map().ma[sim::transport::MapLayers::index(cell.x, cell.y)] & 0x08U) != 0;
    return describe_cell_text(info, owned, lang_);
}

void EditorShell::ui_inspector() {
    const Str heading = expert_ ? Str::panel_inspector : Str::panel_info;
    if (ImGui::Begin(title(t(heading), kInspectorId).c_str()) && map_) {
        const std::optional<render::Point> target = selection_ ? selection_ : cursor_;
        if (!target) {
            ImGui::TextDisabled("%s", t(Str::no_cell));
        } else if (!expert_) {
            // Simple mode (#71 item 16): what is here, in words.
            ImGui::Text("%s (%d, %d)", t(Str::cell), target->x, target->y);
            ImGui::TextWrapped("%s", cell_text(*target).c_str());
        } else {
            const int x = target->x;
            const int y = target->y;
            const world::MapData& m = *map_;
            const auto type = m.cell_type(x, y);
            const auto entry = m.track_entry(x, y);
            const world::CornerHeights c = m.corners(x, y);
            ImGui::Text("%s (%d, %d)", t(Str::cell), x, y);
            ImGui::Text("%s 0x%s", t(Str::cell_type), hex(type, 3).c_str());
            ImGui::Text("%s 0x%s", t(Str::track_entry), hex(entry, 3).c_str());
            ImGui::Text("%s MH 0x%s (%d.%d)", t(Str::height), hex(m.height_raw(x, y), 2).c_str(), m.height_level(x, y),
                        m.height_quarter(x, y));
            ImGui::Text("%s %d %d %d %d", t(Str::corners), c.c[0], c.c[1], c.c[2], c.c[3]);
            ImGui::Text("%s 0x%s", t(Str::building_state), hex(m.ma_raw(x, y), 2).c_str());
            ImGui::Text("%s %d", t(Str::landclass), (m.mr_word(x, y) >> 10U) & 3U);
            if (ImGui::BeginTable("stacks", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit)) {
                ImGui::TableSetupColumn("L");
                ImGui::TableSetupColumn(t(Str::stack_db));
                ImGui::TableSetupColumn(t(Str::stack_dr));
                ImGui::TableHeadersRow();
                for (int level = 15; level >= 0; --level) {
                    const std::uint8_t db = type < m.cell_types() ? m.db_sprite(type, level) : world::kNoSprite;
                    const std::uint8_t dr = level < 12 ? m.dr_sprite(entry, level) : world::kNoSprite;
                    if (db == world::kNoSprite && dr == world::kNoSprite) {
                        continue;
                    }
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", level);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(db == world::kNoSprite ? ".." : hex(db, 2).c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(dr == world::kNoSprite ? ".." : hex(dr, 2).c_str());
                }
                ImGui::EndTable();
            }
        }
    }
    ImGui::End();
}

void EditorShell::ui_catalogue() {
    if (!expert_) {
        return;  // raw stacks, DC counters and other maps' palettes: expert mode only (#71 item 1)
    }
    if (focus_catalogue_) {
        ImGui::SetNextWindowFocus();
        focus_catalogue_ = false;
    }
    if (ImGui::Begin(title(t(Str::panel_catalogue), kCatalogueId).c_str()) && doc_) {
        auto found = catalogue_.draw(*doc_, res_.maps, lang_);
        if (const auto on = catalogue_.take_unlimited_request()) {
            const editor::Result r = doc_->set_unlimited_catalogue(*on);
            status_ = r.ok() ? std::string{tr(*on ? Str::unlimited_on : Str::unlimited_off, lang_)} : r.message;
        }
        if (found) {
            std::vector<Marker> marks;
            for (const render::Point c : *found) {
                marks.push_back({.cell = c, .text = std::format("({}, {})", c.x, c.y)});
            }
            status_ = std::format("{}: {}", tr(Str::cells_found, lang_), marks.size());
            set_markers(std::move(marks));
        }
    }
    ImGui::End();
}

const std::vector<editor::Finding>& EditorShell::findings() {
    if (!doc_) {
        findings_.clear();
        findings_hash_.clear();
        return findings_;
    }
    // While a stroke is open every mouse move changes the map: the old list stays until the stroke ends (no lag, the
    // panel says so), then one check runs (#242).
    if (findings_hash_ != doc_->state_hash() && !(stroke_open_ && !findings_hash_.empty())) {
        findings_ = editor::validate(*doc_);  // the same options as the exports
        findings_hash_ = doc_->state_hash();
        if (fix_cursor_ >= findings_.size()) {
            fix_cursor_ = 0;
        }
        OA4_LOG_DEBUG("editor.validate", "live check: {} finding(s)", findings_.size());
    }
    return findings_;
}

namespace {

ImVec4 severity_colour(editor::Severity s) {
    switch (s) {
        case editor::Severity::error:
            return {1.0F, 0.35F, 0.3F, 1.0F};
        case editor::Severity::warning:
            return {1.0F, 0.8F, 0.3F, 1.0F};
        case editor::Severity::info:
            break;
    }
    return {0.6F, 0.75F, 1.0F, 1.0F};
}

}  // namespace

void EditorShell::ui_validation() {
    // The tab title carries the counts (errors|warnings|info), also while the panel is behind another tab.
    std::string heading = t(Str::panel_validation);
    if (doc_) {
        const auto& l = findings();
        heading += std::format(" ({}|{}|{})", editor::count_severity(l, editor::Severity::error),
                               editor::count_severity(l, editor::Severity::warning),
                               editor::count_severity(l, editor::Severity::info));
    }
    if (ImGui::Begin((heading + kValidationId).c_str())) {
        if (!blocking_.empty()) {
            ImGui::TextColored(severity_colour(editor::Severity::error), "%s %zu", t(Str::validation_blocking),
                               blocking_.size());
        }
        const std::vector<editor::Finding>& list = findings();
        const std::array<Str, 3> names{Str::validation_error, Str::validation_warning, Str::validation_info};
        std::array<std::vector<std::size_t>, 3> groups;
        for (std::size_t i = 0; i < list.size(); ++i) {
            groups[static_cast<std::size_t>(list[i].severity)].push_back(i);
        }
        // Count badges, then the jump button.
        for (std::size_t g = 0; g < groups.size(); ++g) {
            ImGui::TextColored(severity_colour(static_cast<editor::Severity>(g)), "%s %zu", t(names[g]),
                               groups[g].size());
            ImGui::SameLine();
        }
        const bool any_cell =
            std::any_of(list.begin(), list.end(), [](const editor::Finding& f) { return f.has_cell(); });
        ImGui::BeginDisabled(!any_cell);
        if (ImGui::Button(std::format("{}###fixnext", t(Str::validation_fix_next)).c_str())) {
            fix_next();
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", t(Str::validation_fix_next_tip));
        }
        if (doc_ && findings_hash_ != doc_->state_hash()) {
            ImGui::TextDisabled("%s", t(Str::validation_stale));
        } else if (list.empty()) {
            ImGui::TextDisabled("%s", t(Str::validation_none));
        } else {
            ImGui::TextDisabled("%s", t(Str::validation_group_tip));
        }
        // A long message scrolls sideways instead of being cut off.
        ImGui::BeginChild("##findings", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
        for (std::size_t g = 0; g < groups.size(); ++g) {
            if (groups[g].empty()) {
                continue;
            }
            const ImVec4 colour = severity_colour(static_cast<editor::Severity>(g));
            ImGui::PushStyleColor(ImGuiCol_Text, colour);
            const bool open =
                ImGui::CollapsingHeader(std::format("{} ({})###sev{}", t(names[g]), groups[g].size(), g).c_str(),
                                        ImGuiTreeNodeFlags_DefaultOpen);
            ImGui::PopStyleColor();
            if (!open) {
                continue;
            }
            for (const std::size_t i : groups[g]) {
                const editor::Finding& f = list[i];
                const std::string where = f.has_cell() ? std::format("({}, {})  ", f.x, f.y) : std::string{};
                const std::string row = std::format("{}[{}] {}##f{}", where, f.rule, f.message, i);
                ImGui::PushStyleColor(ImGuiCol_Text, colour);
                const bool clicked = ImGui::Selectable(
                    row.c_str(), selection_ && f.has_cell() && *selection_ == render::Point{f.x, f.y});
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() && !f.has_cell()) {
                    ImGui::SetTooltip("%s", t(Str::validation_no_cell));
                }
                if (clicked && f.has_cell()) {
                    selection_ = render::Point{f.x, f.y};
                    view_.centre_on(*selection_);
                }
            }
        }
        if (blocking_.empty()) {  // search hits; a refused export's markers repeat the findings above
            for (std::size_t i = 0; i < markers_.size(); ++i) {
                const Marker& m = markers_[i];
                const std::string row = std::format("({}, {})  {}##m{}", m.cell.x, m.cell.y, m.text, i);
                if (ImGui::Selectable(row.c_str(), selection_ == m.cell)) {
                    selection_ = m.cell;
                    view_.centre_on(m.cell);
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void EditorShell::ui_history() {
    if (ImGui::Begin(title(t(Str::panel_history), kHistoryId).c_str()) && doc_) {
        const editor::History& h = doc_->history();
        std::optional<std::size_t> target;
        if (h.dropped() > 0) {
            ImGui::TextDisabled("%zu %s", h.dropped(), t(Str::history_dropped));
        }
        if (ImGui::Selectable(t(Str::history_start), h.cursor() == 0)) {
            target = 0;
        }
        for (std::size_t i = 0; i < h.steps().size(); ++i) {
            const editor::Step& s = h.steps()[i];
            const bool applied = i < h.cursor();
            const std::string row = std::format("{}. {} ({})##h{}", i + 1, s.label, s.commands.size(), i);
            if (!applied) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
            }
            if (ImGui::Selectable(row.c_str(), h.cursor() == i + 1)) {
                target = i + 1;
            }
            if (!applied) {
                ImGui::PopStyleColor();
            }
            if (ImGui::IsItemHovered() && !s.commands.empty()) {
                ImGui::SetTooltip("%s", s.commands.front().c_str());
            }
        }
        while (target && doc_->history().cursor() > *target && undo()) {
        }
        while (target && doc_->history().cursor() < *target && redo()) {
        }
    }
    ImGui::End();
}

std::string map_label(const KnownMap& map, Lang lang) {
    const std::string edition = edition_label(map.edition, lang);
    return edition.empty() ? map.name : std::format("{} - {}", map.name, edition);
}

std::vector<const KnownMap*> grouped_maps(const std::vector<KnownMap>& maps) {
    std::vector<std::string> order;  // editions by first appearance
    const auto rank = [&order](const KnownMap* m) {
        const auto it = std::ranges::find(order, m->edition);
        return static_cast<std::size_t>(it - order.begin());
    };
    std::vector<const KnownMap*> out;
    for (const KnownMap& m : maps) {
        if (std::ranges::find(order, m.edition) == order.end()) {
            order.push_back(m.edition);
        }
        out.push_back(&m);
    }
    std::ranges::stable_sort(out, {}, rank);
    return out;
}

void EditorShell::ui_dialogs() {
    auto& path = path_buf_;
    auto& name = name_buf_;
    if (pending_) {
        ImGui::OpenPopup("###discard");
    }
    if (begin_modal(t(Str::discard_changes), "###discard")) {
        dialog_message(t(Str::discard_message));
        // #308: Save, Discard or Cancel. A save that needs "Save as" (a new or original map) or fails cancels.
        if (ImGui::Button(t(Str::file_save))) {
            const Action a = pending_.value_or(Action::none);
            pending_.reset();
            ImGui::CloseCurrentPopup();
            if (save() && doc_ && !doc_->dirty()) {
                run_action(a);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(t(Str::discard_button))) {
            const Action a = pending_.value_or(Action::none);
            pending_.reset();
            ImGui::CloseCurrentPopup();
            run_action(a);
        }
        ImGui::SameLine();
        if (ImGui::Button(t(Str::cancel)) || !pending_) {
            pending_.reset();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (exit_stage_ != ExitStage::none) {
        ImGui::OpenPopup("###exit");
    }
    if (begin_modal(t(Str::exit_title), "###exit")) {
        if (exit_stage_ == ExitStage::save) {
            dialog_message(t(Str::exit_save_question));
            if (ImGui::Button(t(Str::file_save))) {
                exit_save(true);
            }
            ImGui::SameLine();
            if (ImGui::Button(t(Str::exit_dont_save))) {
                exit_save(false);
            }
        } else if (exit_stage_ == ExitStage::target) {
            if (ImGui::Button(t(Str::exit_main_menu))) {
                exit_to(true);
            }
            ImGui::SameLine();
            if (ImGui::Button(t(Str::file_quit))) {
                exit_to(false);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(t(Str::cancel)) || exit_stage_ == ExitStage::none) {
            cancel_exit();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (open_dialog_) {
        open_dialog_ = false;
        ImGui::OpenPopup("###open");
    }
    if (begin_modal(t(Str::open_title), "###open")) {
        ImGui::SetNextItemWidth(std::min(480.0F, ImGui::GetMainViewport()->WorkSize.x * 0.6F));
        ImGui::InputText(t(Str::open_folder), path.data(), path.size());
        std::optional<fs::path> chosen;
        if (!res_.maps.empty() || !config_.user_root.empty()) {
            ImGui::TextDisabled("%s", t(Str::open_known));
            // #342: the list scrolls in its own child sized to the window; OK/Cancel stay below it at any UI scale.
            const float line = ImGui::GetFrameHeightWithSpacing();
            // #349: what stands around the list (title bar, padding, folder input, caption, buttons, spacing) is
            // subtracted from the window, so the dialog never exceeds it; only the list shrinks (to one row).
            const ImGuiStyle& style = ImGui::GetStyle();
            const float around = ImGui::GetFrameHeight() + 2.0F * style.WindowPadding.y + 4.0F * line +
                                 2.0F * style.FramePadding.y + 2.0F * style.ItemSpacing.y;
            const float room = 0.95F * ImGui::GetMainViewport()->WorkSize.y - around;
            ImGui::BeginChild("###knownlist", ImVec2(0.0F, std::clamp(room, 1.0F * line, 14.0F * line)), true);
            // #307: "NAME - edition" in the game's own spelling (decoded to UTF-8); the folder is the tooltip.
            int row = 0;
            for (const KnownMap* m : grouped_maps(res_.maps)) {
                if (ImGui::Selectable(std::format("{}###known{}", map_label(*m, lang_), row++).c_str())) {
                    chosen = m->folder;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", log::path_str(m->folder).c_str());
                }
            }
            std::error_code ec;
            const fs::path mine = editor::editor_dirs(config_.user_root).maps;
            if (!config_.user_root.empty() && fs::is_directory(mine, ec)) {
                for (const auto& e : fs::directory_iterator(mine, ec)) {
                    if (e.is_directory(ec) && ImGui::Selectable(log::path_str(e.path()).c_str())) {
                        chosen = e.path();
                    }
                }
            }
            ImGui::EndChild();
        }
        if (ImGui::Button(t(Str::ok)) && path[0] != '\0') {
            chosen = fs::path{std::string{path.data()}};
        }
        ImGui::SameLine();
        if (ImGui::Button(t(Str::cancel))) {
            ImGui::CloseCurrentPopup();
        }
        if (chosen) {
            to_buffer(path, log::path_str(*chosen));
            ImGui::CloseCurrentPopup();
            open(*chosen);
        }
        ImGui::EndPopup();
    }
    if (save_dialog_) {
        save_dialog_ = false;
        to_buffer(name, doc_ ? doc_->name() : std::string{});
        ImGui::OpenPopup("###saveas");
    }
    if (begin_modal(t(Str::save_as_title), "###saveas")) {
        ImGui::InputText(t(Str::save_as_name), name.data(), name.size());
        const fs::path root = config_.user_root.empty() ? fs::current_path() : config_.user_root;
        const fs::path target = editor::editor_dirs(root).maps / editor::folder_name(name.data());
        ImGui::Text("%s: %s", t(Str::save_as_target), log::path_str(target).c_str());
        if (ImGui::Button(t(Str::ok))) {
            ImGui::CloseCurrentPopup();
            save_as(target);
        }
        ImGui::SameLine();
        if (ImGui::Button(t(Str::cancel))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ui_export_dialog();
    if (auto generated = generate_.ui(lang_)) {
        replace_document(std::move(generated), {}, false);
        set_status(Str::status_opened, doc_->display_name());
    }
}

void EditorShell::ui_export_dialog() {
    if (export_dialog_ != 0 && doc_) {
        const fs::path root = config_.user_root.empty() ? fs::current_path() : config_.user_root;
        const fs::path out = root / "editor" / "export";
        const std::string leaf = editor::folder_name(doc_->name());
        switch (export_dialog_) {
            case 1:
                to_buffer(export_path_, log::path_str(out / std::format("MAP{:02}", doc_->av().scenario())));
                break;
            case 2:
                to_buffer(export_path_, log::path_str(out / "SAV01"));
                break;
            case 3:
                to_buffer(export_path_, log::path_str(out / "packages" / leaf));
                {
                    const save::Json* a = doc_->map_info().find("author");
                    const save::Json* l = doc_->map_info().find("license");
                    to_buffer(author_buf_, a != nullptr ? a->as_string() : std::string{});
                    to_buffer(license_buf_, l != nullptr ? l->as_string() : std::string{});
                }
                break;
            default:
                to_buffer(dosbox_buf_, log::path_str(config_.dosbox_drive_c));
                export_slot_ = static_cast<int>(std::clamp<unsigned>(doc_->av().scenario(), 1, 10));
                export_save_slot_ = 1;
                export_with_save_ = false;
                slots_key_.clear();  // refresh the lists
                break;
        }
        export_overwrite_ = false;
        ImGui::OpenPopup("###export");
        dialog_kind_ = export_dialog_;
        export_dialog_ = 0;
    }
    const std::array<Str, 4> titles{Str::export_map, Str::export_save, Str::export_package, Str::export_dosbox};
    const Str heading = titles[static_cast<std::size_t>(std::clamp(dialog_kind_, 1, 4) - 1)];
    if (!begin_modal(t(heading), "###export")) {
        return;
    }
    bool dosbox_blocked = false;   // the chosen slot belongs to the game
    bool dosbox_replaces = false;  // the chosen slot holds an own map
    if (dialog_kind_ == 4) {
        ImGui::SetNextItemWidth(480.0F);
        ImGui::InputText(t(Str::export_drive_c), dosbox_buf_.data(), dosbox_buf_.size());
        const fs::path drive{std::string{dosbox_buf_.data()}};
        if (slots_key_ != log::path_str(drive)) {  // drive C changed or dialog just opened
            slots_key_ = log::path_str(drive);
            map_slots_ = editor::list_dosbox_slots(drive, editor::SlotKind::map);
            save_slots_ = editor::list_dosbox_slots(drive, editor::SlotKind::save);
        }
        ImGui::TextUnformatted(t(Str::dosbox_slots));
        const auto state_text = [&](editor::SlotState st) {
            return t(st == editor::SlotState::empty ? Str::dosbox_slot_free
                     : st == editor::SlotState::own ? Str::dosbox_slot_own
                                                    : Str::dosbox_slot_original);
        };
        if (ImGui::BeginTable("###dosbox_slots", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn(t(Str::export_slot));
            ImGui::TableSetupColumn("");
            ImGui::TableSetupColumn("");
            ImGui::TableSetupColumn(t(Str::dosbox_profile));
            for (const editor::DosboxSlot& sl : map_slots_) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const bool chosen = static_cast<int>(sl.slot) == export_slot_;
                if (ImGui::Selectable(std::format("MAP{:02}###slot{}", sl.slot, sl.slot).c_str(), chosen,
                                      ImGuiSelectableFlags_SpanAllColumns)) {
                    export_slot_ = static_cast<int>(sl.slot);
                }
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(state_text(sl.state));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(sl.name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%u", sl.slot);
            }
            ImGui::EndTable();
        }
        const editor::DosboxSlot& chosen = map_slots_[static_cast<std::size_t>(std::clamp(export_slot_, 1, 10) - 1)];
        dosbox_blocked = chosen.state == editor::SlotState::original;
        dosbox_replaces = chosen.state == editor::SlotState::own;
        ImGui::Text("-> %s", log::path_str(chosen.folder).c_str());
        if (dosbox_blocked) {
            ImGui::TextColored(ImVec4(1.0F, 0.5F, 0.4F, 1.0F), "%s", t(Str::dosbox_original_hint));
        } else if (dosbox_replaces) {
            ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.3F, 1.0F), "%s", t(Str::dosbox_replace_hint));
            ImGui::Checkbox(t(Str::dosbox_backup), &export_backup_);
        }
        ImGui::Checkbox(t(Str::dosbox_with_save), &export_with_save_);
        if (export_with_save_) {
            ImGui::SliderInt(t(Str::dosbox_save_slot), &export_save_slot_, 1, 10, "SAV%02d");
            const editor::DosboxSlot& sv =
                save_slots_[static_cast<std::size_t>(std::clamp(export_save_slot_, 1, 10) - 1)];
            ImGui::Text("   %s", state_text(sv.state));
            dosbox_blocked = dosbox_blocked || sv.state == editor::SlotState::original;
            dosbox_replaces = dosbox_replaces || sv.state == editor::SlotState::own;
        }
    } else {
        ImGui::SetNextItemWidth(480.0F);
        ImGui::InputText(t(Str::export_target), export_path_.data(), export_path_.size());
    }
    if (dialog_kind_ == 3) {
        ImGui::InputText(t(Str::export_author), author_buf_.data(), author_buf_.size());
        ImGui::InputText(t(Str::export_license), license_buf_.data(), license_buf_.size());
        ImGui::InputText(t(Str::export_mod_id), mod_id_buf_.data(), mod_id_buf_.size());
        ImGui::Checkbox(t(Str::export_zip), &export_zip_);
    }
    if (dialog_kind_ == 1 || dialog_kind_ == 4) {
        const editor::ScenarioOptions o = editor::scenario_options_from_json(doc_->map_info());
        if (o.start_cash || o.start_date) {
            ImGui::TextDisabled("%s", t(Str::export_save_hint));
        }
    }
    if (dialog_kind_ != 4) {
        ImGui::Checkbox(t(Str::export_overwrite), &export_overwrite_);
    }
    ImGui::BeginDisabled(dosbox_blocked);
    if (ImGui::Button(dosbox_replaces ? t(Str::dosbox_replace) : t(Str::ok))) {
        ImGui::CloseCurrentPopup();
        const fs::path target{std::string{export_path_.data()}};
        switch (dialog_kind_) {
            case 1:
                export_map(target, export_overwrite_);
                break;
            case 2:
                export_scenario_save(target, export_overwrite_);
                break;
            case 3: {
                editor::PackageSettings s;
                s.author = author_buf_.data();
                s.license = license_buf_.data();
                s.mod_id = mod_id_buf_.data();
                s.zip = export_zip_;
                fs::path out = target;
                if (s.zip && out.extension() != ".zip") {
                    out += ".zip";
                }
                export_package(out, s, export_overwrite_);
                break;
            }
            default:
                set_dosbox_drive_c(fs::path{std::string{dosbox_buf_.data()}});
                // The button text told the player that an own map is replaced: that is the confirmation.
                if (copy_to_dosbox(static_cast<unsigned>(export_slot_), true, export_backup_) && export_with_save_) {
                    export_scenario_save_to_dosbox(static_cast<unsigned>(export_save_slot_), true, export_backup_);
                }
                slots_key_.clear();
                break;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(t(Str::cancel))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::string EditorShell::key_text(app::KeyAction action) const {
    return app::key_label(action, key_language(lang_));
}

void EditorShell::ui_help() {
    if (!help_open_) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 38.0F, ImGui::GetFontSize() * 30.0F),
                             ImGuiCond_FirstUseEver);
    if (ImGui::Begin(title(t(Str::help_title), "###keyhelp").c_str(), &help_open_)) {
        ImGui::TextWrapped("%s", t(Str::help_intro));
        ImGui::TextWrapped("%s", t(Str::help_rebind));
        const app::Language l = key_language(lang_);
        const bool de = lang_ == Lang::de;
        const auto section = [&](const char* heading, app::KeyContext context) {
            if (ImGui::CollapsingHeader(heading, ImGuiTreeNodeFlags_DefaultOpen) &&
                ImGui::BeginTable(heading, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthStretch, 1.0F);
                ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch, 2.2F);
                for (const app::KeyBinding& b : app::key_bindings()) {
                    if (b.context != context) {
                        continue;
                    }
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextWrapped("%s", app::key_label(b.action, l).c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextWrapped("%s", std::string{de ? b.text_de : b.text_en}.c_str());
                }
                ImGui::EndTable();
            }
        };
        section(de ? "Karteneditor" : "Map editor", app::KeyContext::editor);
        section(de ? "Karteneditor: Bahnhof-Werkzeug" : "Map editor: Station tool", app::KeyContext::editor_station);
        if (ImGui::CollapsingHeader(t(Str::help_diff_title), ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const Str id : {Str::help_diff_secondary, Str::help_diff_over, Str::help_diff_wheel}) {
                ImGui::Bullet();
                ImGui::TextWrapped("%s", t(id));
            }
        }
        if (ImGui::CollapsingHeader(t(Str::help_legacy_title), ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const Str id : {Str::help_legacy_right, Str::help_legacy_pages, Str::help_legacy_wheel}) {
                ImGui::Bullet();
                ImGui::TextWrapped("%s", t(id));
            }
        }
    }
    ImGui::End();
}

void EditorShell::ui_shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) {
        return;
    }
    // #310: io.WantCaptureKeyboard is true for as long as any panel has the keyboard focus (the window enables
    // keyboard navigation), which blocked every key after a click on a panel. Only a dialog, which owns the keyboard,
    // or a widget being edited / dragged does.
    const bool dialog = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (dialog) {
        return;
    }
    const bool widget_busy = ImGui::IsAnyItemActive();
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
        const auto key = static_cast<ImGuiKey>(k);
        if (!ImGui::IsKeyPressed(key, false)) {
            continue;
        }
        const auto code = chord_key(key);
        if (!code) {
            continue;
        }
        const Chord chord{.key = *code, .ctrl = io.KeyCtrl, .shift = io.KeyShift, .alt = io.KeyAlt};
        if (widget_busy && !chord.ctrl) {
            continue;  // a widget is in use: only the Ctrl shortcuts stay global
        }
        (void)key_press(chord);
    }
    if (!widget_busy && !io.NavVisible) {
        const std::array<std::pair<ImGuiKey, render::ScrollDir>, 4> arrows{
            {{ImGuiKey_UpArrow, render::ScrollDir::up},
             {ImGuiKey_DownArrow, render::ScrollDir::down},
             {ImGuiKey_LeftArrow, render::ScrollDir::left},
             {ImGuiKey_RightArrow, render::ScrollDir::right}}};
        for (const auto& [key, dir] : arrows) {
            if (ImGui::IsKeyPressed(key, true)) {
                view_.scroll_cells(dir, 1);
            }
        }
    }
}

void EditorShell::ui_map_input(const render::Presentation& where) {
    // The map area is the central dock node; the panels cover the rest of the canvas.
    if (const ImGuiDockNode* centre = ImGui::DockBuilderGetCentralNode(dock_id_)) {
        const render::Point a = to_canvas(where, centre->Pos);
        const render::Point b =
            to_canvas(where, ImVec2(centre->Pos.x + centre->Size.x, centre->Pos.y + centre->Size.y));
        const render::Rect area{a.x, a.y, b.x - a.x, b.y - a.y};
        if (area != view_.area() && !area.empty()) {
            view_.set_area(area);
        }
    }
    const ImGuiIO& io = ImGui::GetIO();
    const bool over_map = !io.WantCaptureMouse && ImGui::IsMousePosValid();
    cursor_.reset();
    const bool buttons_up = !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right);
    if (!doc_ || !over_map) {
        if (stroke_open_ && buttons_up) {
            end_stroke();
        }
        if (buttons_up) {
            drag_start_.reset();  // released outside the map: the drag is dropped
        }
        return;
    }
    const render::Point p = to_canvas(where, io.MousePos);
    if (const auto hit = render::pick_cell(view_.viewport(), doc_->map().mh, p,
                                           uses_working_level(tool_) ? working_level_ : std::nullopt)) {
        cursor_ = hit->cell;
    }
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0F)) {
        const ImVec2 s = io.DisplayFramebufferScale;
        render::Point d{};
        if (where.curvature > 0.0F) {
            // Map both pointer positions through the curve so the map follows the pointer where the player sees it
            // (#450).
            const auto win = [&s](ImVec2 pos) {
                return render::Point{static_cast<std::int32_t>(std::floor(pos.x * s.x)),
                                     static_cast<std::int32_t>(std::floor(pos.y * s.y))};
            };
            const ImVec2 prev{io.MousePos.x - io.MouseDelta.x, io.MousePos.y - io.MouseDelta.y};
            const render::Point m = render::drag_delta_logical(where, win(prev), win(io.MousePos));
            d = {-m.x, -m.y};
        } else {
            const float scale = static_cast<float>(std::max(where.scale, 1));
            d = {static_cast<std::int32_t>(std::lround(-io.MouseDelta.x * s.x / scale)),
                 static_cast<std::int32_t>(std::lround(-io.MouseDelta.y * s.y / scale))};
        }
        view_.scroll_pixels({d.x * view_.zoom(), d.y * view_.zoom()});
    }
    const Modifiers mods{.ctrl = io.KeyCtrl, .shift = io.KeyShift, .alt = io.KeyAlt};
    if (io.MouseWheel != 0.0F) {
        wheel(io.MouseWheel > 0.0F ? 1 : -1, mods);
    }
    // The game's click conventions (#196): Ctrl = remove, Shift = build over; the right button is the old remove key.
    const auto intent_of = [&mods](ImGuiMouseButton button) {
        return click_intent(button == ImGuiMouseButton_Right ? Button::right : Button::left, mods);
    };
    const auto note_old = [](const ClickIntent& i) {
        if (i.legacy) {
            OA4_LOG_DEBUG("editor.ui", "old editor key used: right click removes; the game's key is Ctrl + click");
        }
    };
    if (tool_ == Tool::select) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            selection_ = cursor_;
        }
        return;
    }
    const bool town_brush = tool_ == Tool::tower && tower_.town_surface();
    if ((tool_ == Tool::ground || tool_ == Tool::building || town_brush) && cursor_) {
        const ClickIntent left = intent_of(ImGuiMouseButton_Left);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !left.secondary) {
            begin_stroke(tool_ == Tool::ground ? "paint ground" : (town_brush ? "paint town" : "place building"));
        }
        if (stroke_open_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            paint(*cursor_, left.over);
        }
        if (stroke_open_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            end_stroke();
        }
        const bool right_click = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if ((ImGui::IsMouseClicked(ImGuiMouseButton_Left) && left.secondary) || right_click) {
            if (right_click) {
                note_old(intent_of(ImGuiMouseButton_Right));
            }
            if (tool_ == Tool::ground) {
                pick_ground(*cursor_);  // the pipette (#71 item 2)
            } else if (town_brush) {
                clear_town(*cursor_);
            } else {
                demolish(*cursor_);
            }
        }
        return;
    }
    if (tool_ == Tool::vehicle) {
        if (cursor_) {
            for (const ImGuiMouseButton button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right}) {
                if (ImGui::IsMouseClicked(button)) {
                    const ClickIntent i = intent_of(button);
                    note_old(i);
                    vehicle_click(*cursor_, i.secondary);
                }
            }
        }
        return;
    }
    if (tool_ == Tool::super_project) {
        if (cursor_) {
            for (const ImGuiMouseButton button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right}) {
                if (ImGui::IsMouseClicked(button)) {
                    const ClickIntent i = intent_of(button);
                    note_old(i);
                    super_project_click(*cursor_, i.secondary);
                }
            }
        }
        return;
    }
    if (tool_ == Tool::tower) {
        if (cursor_) {
            for (const ImGuiMouseButton button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right}) {
                if (ImGui::IsMouseClicked(button)) {
                    const ClickIntent i = intent_of(button);
                    note_old(i);
                    tower_click(*cursor_, i.secondary);
                }
            }
        }
        return;
    }
    if (is_transport_tool()) {
        // The game's construction tools: the press cell starts, the release cell ends a drag (or the click); Ctrl is
        // the remove mode (the right button too, as before). One undo step per drag or click.
        for (const ImGuiMouseButton button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right}) {
            if (cursor_ && ImGui::IsMouseClicked(button) && !drag_start_) {
                const ClickIntent i = intent_of(button);
                note_old(i);
                drag_start_ = cursor_;
                drag_remove_ = i.secondary;
                drag_button_ = button;
            }
            if (drag_start_ && drag_button_ == button && ImGui::IsMouseReleased(button)) {
                if (cursor_) {
                    if (transport_.drags(tool_)) {
                        transport_drag(*drag_start_, *cursor_, drag_remove_);
                    } else {
                        transport_click(*drag_start_, drag_remove_);
                    }
                }
                drag_start_.reset();
            }
        }
        if (buttons_up) {
            drag_start_.reset();
        }
        return;
    }
    if (tool_ == Tool::height && cursor_) {
        // The terrain tool: one transaction per mouse stroke, one brush application per cell entered. Ctrl (or the
        // right button, as before) lowers.
        for (const ImGuiMouseButton button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right}) {
            if (ImGui::IsMouseClicked(button) && !stroke_open_) {
                const ClickIntent i = intent_of(button);
                note_old(i);
                terrain_.start(*doc_, *cursor_, i.secondary);
                begin_stroke(terrain_.stroke_label().c_str());
                stroke_delta_ = i.secondary ? -1 : 1;
                drag_button_ = button;
            }
            if (stroke_open_ && drag_button_ == button && ImGui::IsMouseDown(button)) {
                stroke_terrain(*cursor_, stroke_delta_ < 0);
            }
            if (stroke_open_ && drag_button_ == button && ImGui::IsMouseReleased(button)) {
                end_stroke();
            }
        }
    }
}

void EditorShell::ui_overlays(const render::Presentation& where) {
    if (!ImGui::GetIO().WantCaptureMouse) {
        // #65, #71 item 8: why a click would be refused, at the pointer, in plain words for every tool.
        if (const std::string why = pointer_reason(); !why.empty()) {
            ImGui::SetTooltip("%s", why.c_str());
        }
    }
    const std::vector<OverlayShape> shapes = overlay_shapes();
    if (shapes.empty()) {
        return;
    }
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const render::Rect a = view_.area();
    dl->PushClipRect(to_points(where, {a.x, a.y}), to_points(where, {a.x + a.w, a.y + a.h}), true);
    for (const OverlayShape& s : shapes) {
        std::array<ImVec2, 4> pts{to_points(where, s.diamond.corner[0]), to_points(where, s.diamond.corner[2]),
                                  to_points(where, s.diamond.corner[3]), to_points(where, s.diamond.corner[1])};
        const float thickness = s.kind == OverlayKind::grid ? 1.0F : 2.0F;
        if (s.kind == OverlayKind::marker || s.kind == OverlayKind::brush) {
            dl->AddConvexPolyFilled(pts.data(), static_cast<int>(pts.size()),
                                    (colour(s.kind) & 0x00FFFFFFU) | 0x40000000U);
        }
        dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), colour(s.kind), ImDrawFlags_Closed, thickness);
    }
    dl->PopClipRect();
}

}  // namespace oa4::editor_ui
