#pragma once
// The map editor shell (docs/design/map-editor.md 8, roadmap M9.3): Dear ImGui panels docked around the game's map
// view (ADR 0015) - tool palette, inspector, catalogue, validation, history - with picking, overlays, shortcuts and
// the file operations (new blank / cleared copy, open a folder or a mod package, save, save as, export to MAPnn /
// scenario save / mod package / DOSBox slot, M9.11). Original maps and package maps open read-only (E8): changes
// are saved with "Save as" only. The editable state is an editor::Document; every change is a command in a
// transaction (one undo step per stroke).
//
//   EditorShell shell(resources, config);
//   shell.open("C:/.../MAP03");
//   each frame: window.begin_ui_frame(); shell.frame(presentation); to_rgba32(shell.framebuffer(), ...); present
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/keymap.hpp"
#include "oa4/editor/autosave.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor_ui/generate_dialog.hpp"
#include "oa4/editor_ui/ghost.hpp"
#include "oa4/editor_ui/panels/catalogue_panel.hpp"
#include "oa4/editor_ui/picture_list.hpp"
#include "oa4/editor_ui/scenario_tool.hpp"
#include "oa4/editor_ui/super_project_tool.hpp"
#include "oa4/editor_ui/terrain_tool.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/editor_ui/tools.hpp"
#include "oa4/editor_ui/tower_tool.hpp"
#include "oa4/editor_ui/transport_tool.hpp"
#include "oa4/editor_ui/ui_scale.hpp"
#include "oa4/editor_ui/vehicle_tool.hpp"
#include "oa4/editor_ui/view.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/world/game_tables.hpp"

namespace oa4::editor_ui {

// A map the open dialog offers (the player's MAP01..MAP10).
struct KnownMap {
    std::string name{};  // UTF-8 for the list (decoded from the game's encoding, #307)
    std::filesystem::path folder{};
    std::string edition{};  // edition id of an imported original map ("de-cd", "en-floppy-a"), empty otherwise
};

// "BERLIN - Deutsche CD": the name and the edition the map comes from (#307); just the name without an edition.
[[nodiscard]] std::string map_label(const KnownMap& map, Lang lang);

// The maps grouped by edition (first appearance keeps its place), the order inside an edition kept.
[[nodiscard]] std::vector<const KnownMap*> grouped_maps(const std::vector<KnownMap>& maps);

// What the editor draws with: the game's map graphics and tables, or the built-in preview set (preview.hpp).
struct EditorResources {
    const render::MapGraphics* graphics = nullptr;  // must outlive the shell
    world::GameTables view_tables{};
    editor::Tables tables{};
    formats::Palette palette{};
    std::vector<KnownMap> maps{};
    bool preview = false;  // made-up graphics (no game data)
};

struct EditorConfig {
    std::filesystem::path user_root{};  // per-user data folder (editor/maps, editor/autosave); empty = no autosave
    Lang lang = Lang::de;
    bool autosave = true;
    int ui_scale = 0;  // UI scale setting in percent, 0 = Auto (display content scale); see ui_scale.hpp
    // Called when the user changes the UI scale (menu, Ctrl+Plus/Minus/0) with the new setting; the app stores it.
    std::function<void(int)> on_ui_scale_changed{};
    // DOSBox drive C for "Copy to DOSBox" (e.g. original/drive_c); the app stores changes made in the dialog.
    std::filesystem::path dosbox_drive_c{};
    std::function<void(const std::filesystem::path&)> on_dosbox_drive_c_changed{};
    // #71: expert mode (View > Expert mode, Ctrl+E) - raw stacks, hex fields, the strictness choice, the catalogue
    // panel and the inspector. Off = the simple mode for players. The app stores changes.
    bool expert = false;
    std::function<void(bool)> on_expert_changed{};
    // #108: the editor was started from the title menu, so leaving it may return there (Hauptmenü) as well as end
    // the program (Beenden).
    bool can_return_to_title = false;
};

// A validation message with its cell (filled by the validator, M9.10).
struct Marker {
    render::Point cell{};
    std::string text{};  // UTF-8
};

// True when `folder` is a map/save folder without an editor provenance (an original map, E5/E8): it is opened
// read-only and never written.
[[nodiscard]] bool is_original_folder(const std::filesystem::path& folder);

class EditorShell {
public:
    EditorShell(const EditorResources& resources, EditorConfig config);
    EditorShell(const EditorShell&) = delete;
    EditorShell& operator=(const EditorShell&) = delete;
    EditorShell(EditorShell&&) = delete;
    EditorShell& operator=(EditorShell&&) = delete;
    ~EditorShell();

    // --- files (menus, command line, tests); failures are logged and shown in the status line ---
    void new_blank(unsigned profile = 1);
    bool new_cleared_copy();
    // #415: a generated map (mapgen::generate) replaces the document, unsaved, with an empty undo history. Runs on the
    // calling thread (scripts, tests; the dialog generates on a worker). False with the reason in the status line.
    bool generate_map(const mapgen::Params& params);
    // Waits for the dialog's generation and opens its result like "Open this map" (scripts, tests); false without one.
    bool accept_generated();
    [[nodiscard]] GenerateDialog& generate_dialog() noexcept { return generate_; }
    bool open(const std::filesystem::path& folder);
    // Writes to `folder`. Refused for the folder of an original map and for an existing folder the editor did not
    // write (the original stays vanilla, E8).
    bool save_as(const std::filesystem::path& folder);
    // Saves to the folder the document came from; read-only documents (originals, new maps) need save_as.
    bool save();
    [[nodiscard]] bool read_only() const noexcept { return read_only_; }
    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }
    [[nodiscard]] editor::Document* document() noexcept { return doc_.get(); }
    // Default Save-as target for the current document: <user root>/editor/maps/<folder_name(name)>.
    [[nodiscard]] std::filesystem::path default_save_folder() const;

    // --- export (M9.11, editor/export.hpp); a refusal shows the validator's blocking findings in the Validation
    // panel and the reason in the status line ---
    bool export_map(const std::filesystem::path& folder, bool overwrite = false);
    bool export_scenario_save(const std::filesystem::path& folder, bool overwrite = false);
    bool export_package(const std::filesystem::path& out, const editor::PackageSettings& settings,
                        bool overwrite = false);
    // Writes the map into <user root>/editor/dosbox/<name> and copies it into slot `slot` of the DOSBox drive C
    // (EditorConfig::dosbox_drive_c).
    // `backup`: the replaced slot folder is copied to INFOGRAM\BACKUP first.
    bool copy_to_dosbox(unsigned slot, bool overwrite = false, bool backup = false);
    // The "scenario as save" straight into SAVnn of the DOSBox drive C (start cash and date for the original).
    bool export_scenario_save_to_dosbox(unsigned slot, bool overwrite = false, bool backup = false);
    void set_dosbox_drive_c(const std::filesystem::path& drive_c);
    [[nodiscard]] const std::filesystem::path& dosbox_drive_c() const noexcept { return config_.dosbox_drive_c; }
    // Findings of the last refused export (empty after a successful one).
    [[nodiscard]] const std::vector<editor::Finding>& blocking() const noexcept { return blocking_; }

    // Live findings of the validator for the current document (errors, warnings, info), recomputed when the map state
    // changed since the last call (#237).
    [[nodiscard]] const std::vector<editor::Finding>& findings();
    // "Fix next" (#242): selects and centres the next finding that has a cell, errors first, then warnings, then
    // info; cycles. Returns false when no finding has a cell.
    bool fix_next();
    // Pixel width of the left, right panels and height of the bottom panels the dock layout asks for, measured with
    // the current font (needs an ImGui frame). Tests compare them with the real panel sizes.
    [[nodiscard]] DockMinimum dock_minimum() const;

    // --- edits (the tools and tests use these) ---
    // Raises (delta > 0) or lowers the corner point of every cell of the brush around `cell` by `delta` quarter
    // levels inside the current stroke (or as one step when no stroke is open). Read-only documents allow edits too;
    // only saving is restricted.
    void begin_stroke(const char* label);
    void stroke_height(render::Point cell, int delta);
    // The terrain tool (the palette's Height tool, M9.4) at `cell` inside the current stroke, or as one step when no
    // stroke is open; `secondary` = right button. Refusals (occupied cells) go to the status line.
    void stroke_terrain(render::Point cell, bool secondary = false);
    [[nodiscard]] TerrainTool& terrain_tool() noexcept { return terrain_; }
    void end_stroke();
    bool undo();
    bool redo();
    // Ground / building / town tool (M9.5, #71): one paint click on `cell` inside the current stroke or as one step.
    // The ground tool paints its ground type (expert mode: or the raw catalogue stack) over the brush area, the town
    // tool its houses or blocks, the building tool the chosen building on the cell. Refusals go to the status line in
    // plain words (expert mode: with the technical message).
    // `build_over` (Shift + click, #242): the building tool first removes what stands on the cell, in the same step.
    void paint(render::Point cell, bool build_over = false);
    // Ground tool, right button (#71 item 2): takes the ground type (and the forest's stage) under the pointer; expert
    // mode with a raw stack: the raw stack. Says in the status line what is there instead.
    void pick_ground(render::Point cell);
    // Town tool, right button on houses or blocks: open land again over the brush area (one step).
    void clear_town(render::Point cell);
    // Building tool, right click: demolishes the building at `cell` (free mode).
    void demolish(render::Point cell);
    [[nodiscard]] CataloguePanel& catalogue() noexcept { return catalogue_; }

    // Rail, road, station and demolish tools (M9.7): one click or one drag of the current tool between map cells,
    // executed as one undo step; `remove` = right button (the game tools' remove mode). Refusals go to the status
    // line. Returns true when the command ran without a refusal.
    bool transport_click(render::Point cell, bool remove = false);
    bool transport_drag(render::Point start, render::Point end, bool remove = false);
    // Tower tool (M9.6): places the tower of the tool's settings at `cell` (or removes the tower there) as one undo
    // step. Refusals go to the status line. Returns true when the command ran without a refusal.
    bool tower_click(render::Point cell, bool remove = false);
    [[nodiscard]] TowerTool& tower_tool() noexcept { return tower_; }

    // Vehicle tool (M9.8): places the selected vehicle at `cell` (or reverses the vehicle there in the reverse mode;
    // `remove` = right button takes it off the map) as one undo step at vehicle_level(cell). Refusals go to the status
    // line. Returns true when the command ran without a refusal.
    bool vehicle_click(render::Point cell, bool remove = false);
    // Super Project tool: set (left) or clear (right) the chosen project through the line of `cell`; one undo step.
    bool super_project_click(render::Point cell, bool remove = false);
    [[nodiscard]] SuperProjectTool& super_project_tool() noexcept { return super_project_; }
    // The level of a vehicle click: the working level (0..11), else the highest track level at the cell, else ground.
    [[nodiscard]] std::int32_t vehicle_level(render::Point cell) const;
    [[nodiscard]] VehicleTool& vehicle_tool() noexcept { return vehicle_; }

    // Scenario tool (key C, M9.9): applies the panel's edit, the AV commands as one undo step (all or none: a refusal
    // rolls the step back and goes to the status line) and then the remake-only options into the map info (not in the
    // undo history, like every map info change). Returns true when everything was applied.
    bool apply_scenario(const ScenarioEdit& edit);
    [[nodiscard]] ScenarioTool& scenario_tool() noexcept { return scenario_; }

    // A command of a tool panel (rename, EXPAND / REDUCE, junction repair, vehicle purchase and schedule) as one undo
    // step.
    bool run_panel_command(const editor::Command& c, const std::string& label);
    // The level the transport tools use at `cell`: the working level (0..11; demolish 0..15) or the cell's ground
    // level (surface).
    [[nodiscard]] std::int32_t transport_level(render::Point cell) const;
    [[nodiscard]] TransportTool& transport_tool() noexcept { return transport_; }
    // The choice pictures (#67); null before the renderer exists.
    [[nodiscard]] ThumbnailCache* thumbnails() noexcept { return thumbs_.get(); }

    // --- view ---
    [[nodiscard]] MapView& view() noexcept { return view_; }
    [[nodiscard]] OverlayOptions& overlays() noexcept { return overlays_; }
    [[nodiscard]] render::MapViewState& view_state() noexcept { return view_state_; }
    [[nodiscard]] Tool tool() const noexcept { return tool_; }
    void set_tool(Tool tool);
    [[nodiscard]] std::optional<std::int32_t> working_level() const noexcept { return working_level_; }
    void set_working_level(std::optional<std::int32_t> level);
    [[nodiscard]] std::int32_t brush() const noexcept { return brush_; }
    void set_brush(std::int32_t size);
    // UI scale (ImGui panels only): the setting (0 = Auto) and the percent that is applied for the display.
    void set_display_scale(float content_scale) noexcept { display_scale_ = content_scale; }
    void set_display_height(int pixels) noexcept { display_height_ = pixels; }
    [[nodiscard]] int ui_scale_setting() const noexcept { return ui_scale_; }
    void set_ui_scale(int setting);  // clamps, tells EditorConfig::on_ui_scale_changed
    void step_ui_scale(int direction);
    [[nodiscard]] int ui_scale_percent() const noexcept;
    void set_language(Lang lang) noexcept { lang_ = lang; }
    [[nodiscard]] Lang language() const noexcept { return lang_; }
    // #71 item 1: simple mode (false, the default) or expert mode; leaving expert mode returns to the game's rules.
    [[nodiscard]] bool expert() const noexcept { return expert_; }
    void set_expert(bool on);
    // True when the current tool (and its choice) paints with the brush: terrain, ground, town houses (#71 item 11).
    [[nodiscard]] bool uses_brush() const noexcept;
    // Why a click of the current tool at the cursor would be refused, in plain words (expert mode: with the technical
    // message); empty when it would work or nothing is under the pointer (#71 item 8).
    [[nodiscard]] std::string pointer_reason() const;
    // The Select tool's "what is here?" for `cell` in words (#71 item 16).
    [[nodiscard]] std::string cell_text(render::Point cell) const;
    // Brings a panel to the front of its tab group on the next frame: tools, inspector, catalogue, validation or
    // history (script and test hook). False for another name.
    bool focus_panel(std::string_view panel);
    void set_markers(std::vector<Marker> markers);
    void apply(const Shortcut& s);

    // --- input conventions of the game (#242, tools.hpp): the ImGui code and the editor script both come here ---
    // A key press as the key table binds it (E / Q level, F1 help, tool keys ...); false when no binding. An old key
    // that still works for one version is logged at DEBUG.
    bool key_press(const Chord& chord);
    // One wheel step (`direction` +1 = away from the player): Alt + wheel the working level, the plain wheel zooms
    // unless the tool turns its choice with it, Ctrl + wheel is the old level key.
    void wheel(int direction, Modifiers mods);
    // The key help window (F1, Help menu).
    [[nodiscard]] bool help_open() const noexcept { return help_open_; }
    void set_help_open(bool open) noexcept { help_open_ = open; }
    // The tool button's tooltip: name, what it does, its key and the keys of its click modifiers (UTF-8).
    [[nodiscard]] std::string tool_tooltip(Tool tool) const;
    // The tooltip of the working level / brush controls, with their keys.
    [[nodiscard]] std::string level_tooltip() const;
    [[nodiscard]] std::string brush_tooltip() const;

    // Canvas size and the map area on it (the central dock area; the whole canvas before the first frame).
    void set_canvas(render::Size size);
    // Redraws the map picture when the document or the view changed, then paints the ghost preview of the current tool
    // at the cursor into it (#65). Called by frame().
    void render_map();
    // True while the ghost preview is painted into framebuffer() (tests).
    [[nodiscard]] bool ghost_painted() const noexcept { return ghost_ && ghost_->painted(); }
    [[nodiscard]] const render::Framebuffer8& framebuffer() const noexcept { return canvas_; }
    // Overlay shapes of the current state (what frame() draws with the ImGui draw list).
    [[nodiscard]] std::vector<OverlayShape> overlay_shapes() const;
    // Cursor cell (set by the mouse in frame(); tests set it directly).
    void set_cursor(std::optional<render::Point> cell) noexcept { cursor_ = cell; }
    [[nodiscard]] std::optional<render::Point> cursor() const noexcept { return cursor_; }

    // One frame of UI: call between Window::begin_ui_frame() and present(). `where` maps the canvas to window
    // pixels (overlays and picking).
    void frame(const render::Presentation& where);
    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    // #108: leaving the editor. request_exit() starts it: unsaved changes first ask Speichern / Nicht speichern /
    // Abbrechen, then (when the editor came from the title) Hauptmenü / Beenden / Abbrechen. The choice sets
    // quit_requested(); to_title() tells where to.
    enum class ExitStage : std::uint8_t { none, save, target };
    void request_exit();
    void exit_save(bool save);  // answer of the save question; a failed or deferred save (Save as) ends the exit
    void exit_to(bool title);   // answer of the target question
    void cancel_exit() noexcept { exit_stage_ = ExitStage::none; }
    [[nodiscard]] ExitStage exit_stage() const noexcept { return exit_stage_; }
    [[nodiscard]] bool to_title() const noexcept { return quit_ && to_title_; }
    void autosave_tick(std::chrono::steady_clock::time_point now);

    [[nodiscard]] const std::string& status() const noexcept { return status_; }
    // Lines for the crash report (design 3): tool, document provenance, the last journal entries.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> crash_info() const;

    // With the "discard changes?" question where needed (New and Open on an unsaved map).
    void request(Action action);

private:
    void draw_picture();
    // The building tool's dry run at `cell` (cached): the command a click sends, accepted or the reason in words.
    struct BuildPreview {
        std::string key{};
        std::optional<editor::Command> command{};
        bool ok = false;
        std::string reason{};
    };
    [[nodiscard]] const BuildPreview& building_preview(render::Point cell) const;
    mutable BuildPreview build_preview_{};
    mutable std::string tower_reason_key_{};  // pointer_reason of the town tool's high-rise (cached dry run)
    mutable std::string tower_reason_{};
    // A refused command in plain words (expert mode: with its message).
    [[nodiscard]] std::string refusal(const editor::Result& r) const;
    // The ground type or town house a paint click puts down, nullopt for the other tools (and raw stacks).
    [[nodiscard]] std::optional<editor::Surface> painted_surface() const noexcept;
    [[nodiscard]] editor::SurfacePlan surface_plan(render::Point cell, editor::Surface s) const;
    [[nodiscard]] std::string surface_reason(const editor::SurfacePlan& p, render::Point cell) const;
    bool paint_surface(render::Point cell, editor::Surface s);
    // The town tool's own rule for a high-rise at `cell` (flat land in simple mode); empty = none.
    [[nodiscard]] std::string tower_refusal(render::Point cell, bool remove) const;
    void update_ghost();
    void replace_document(std::unique_ptr<editor::Document> doc, std::filesystem::path folder, bool read_only);
    void set_status(Str what, const std::string& detail = {});
    [[nodiscard]] const char* t(Str id) const noexcept { return tr(id, lang_); }

    // ImGui parts (shell.cpp).
    void ui_dockspace();
    void ui_menu();
    void ui_tools();
    void ui_inspector();
    void ui_catalogue();
    void ui_validation();
    void ui_history();
    void ui_toolbar();
    void ui_dialogs();
    void ui_export_dialog();
    bool finish_export(editor::ExportResult r);
    const mods::OriginalFiles& originals();
    void ui_map_input(const render::Presentation& where);
    void ui_overlays(const render::Presentation& where);
    void ui_shortcuts();
    void ui_help();
    [[nodiscard]] std::string key_text(app::KeyAction action) const;  // as the menus and tooltips show a key
    void run_action(Action action);
    bool run_tool_command(const ToolCommand& c);
    [[nodiscard]] bool is_transport_tool() const noexcept;

    const EditorResources& res_;
    EditorConfig config_;
    Lang lang_;
    int ui_scale_ = 0;
    bool expert_ = false;
    float display_scale_ = 1.0F;
    int display_height_ = 0;  // pixel height of the window's display, 0 = unknown
    std::unique_ptr<render::MapRenderer> renderer_;
    std::unique_ptr<ThumbnailCache> thumbs_;
    std::optional<EditorGhost>
        ghost_;  // #65: what a click would build, in the map picture  // pictures of the tool panels' choices (#67)
    const char* focus_panel_ = nullptr;  // ImGui id of the panel focus_panel() brings forward
    bool focus_catalogue_ = false;       // the ground tool was chosen: bring the catalogue panel forward
    render::MapViewState view_state_{};
    render::Framebuffer8 canvas_;
    MapView view_;
    OverlayOptions overlays_{};

    std::unique_ptr<editor::Document> doc_;
    std::optional<world::MapData> map_;
    std::string drawn_hash_{};
    render::MapViewport drawn_view_{};
    bool picture_dirty_ = true;
    std::filesystem::path folder_{};
    bool read_only_ = false;
    std::unique_ptr<editor::Autosaver> autosaver_;

    Tool tool_ = Tool::select;
    std::optional<std::int32_t> working_level_{};
    std::int32_t brush_ = 1;
    std::optional<render::Point> cursor_{};
    std::optional<render::Point> selection_{};
    std::vector<Marker> markers_{};
    std::vector<render::Point> marker_cells_{};
    std::vector<render::Point> stroke_cells_{};  // cells already changed in the current stroke
    int stroke_delta_ = 0;
    TerrainTool terrain_{};
    bool stroke_open_ = false;
    CataloguePanel catalogue_{};
    TransportTool transport_{};
    TowerTool tower_{};
    VehicleTool vehicle_{};
    SuperProjectTool super_project_{};
    ScenarioTool scenario_{};
    // The tower panel's storey preview and the inputs it was drawn for.
    std::vector<TowerPart> tower_parts_{};
    std::array<std::int32_t, 4> tower_key_{-1, -1, -1, -1};
    std::optional<render::Point> drag_start_{};  // press cell of a transport drag or click
    bool drag_remove_ = false;
    int drag_button_ = 0;  // the mouse button of the drag or stroke in progress (ImGuiMouseButton)
    bool help_open_ = false;

    // UI state.
    std::uint32_t dock_id_ = 0;
    bool layout_built_ = false;
    bool reset_layout_ = false;
    int layout_scale_ = 0;           // panel scale the dock layout was built for
    std::optional<Action> pending_;  // waits for "discard changes?"
    bool open_dialog_ = false;
    GenerateDialog generate_;
    bool save_dialog_ = false;
    std::array<char, 1024> path_buf_{};  // open dialog
    std::array<char, 64> name_buf_{};    // save-as dialog
    // Export dialog: which export (0 = none, 1 map, 2 save, 3 package, 4 DOSBox) and its fields.
    int export_dialog_ = 0;  // requested by the menu; opens the popup next frame
    int dialog_kind_ = 1;    // the open popup's export
    std::array<char, 1024> export_path_{};
    std::array<char, 1024> dosbox_buf_{};
    std::array<char, 64> author_buf_{};
    std::array<char, 64> license_buf_{};
    std::array<char, 64> mod_id_buf_{};
    int export_slot_ = 1;
    int export_save_slot_ = 1;
    bool export_backup_ = true;
    bool export_with_save_ = false;
    std::vector<editor::DosboxSlot> map_slots_{};  // the DOSBox dialog's slot lists, refreshed with drive_c_key_
    std::vector<editor::DosboxSlot> save_slots_{};
    std::string slots_key_{};
    bool export_zip_ = false;
    bool export_overwrite_ = false;
    std::vector<editor::Finding> blocking_{};
    std::vector<editor::Finding> findings_{};  // live validator results, valid for findings_hash_
    std::string findings_hash_{};
    std::size_t fix_cursor_ = 0;  // position of the next "fix next" jump in the severity-ordered findings
    float layout_w_ = 0.0F;       // work area the dock layout was built for
    float layout_h_ = 0.0F;
    std::unique_ptr<mods::OriginalFiles> originals_;  // the original-file guard (built-in edition database)
    std::string status_{};
    bool quit_ = false;
    bool to_title_ = false;
    ExitStage exit_stage_ = ExitStage::none;
};

}  // namespace oa4::editor_ui
