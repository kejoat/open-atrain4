#include "oa4/editor_ui/script.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <format>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/shell.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/mapgen/params.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::editor_ui {

namespace {

using render::Point;
using save::Json;

struct ToolName {
    std::string_view name;
    Tool tool;
};
constexpr std::array<ToolName, 12> kToolNames{{{"select", Tool::select},
                                               {"height", Tool::height},
                                               {"ground", Tool::ground},
                                               {"building", Tool::building},
                                               {"town", Tool::tower},
                                               {"rail", Tool::rail},
                                               {"road", Tool::road},
                                               {"station", Tool::station},
                                               {"demolish", Tool::demolish},
                                               {"vehicle", Tool::vehicle},
                                               {"super_project", Tool::super_project},
                                               {"scenario", Tool::scenario}}};

// Typed field access; every failure names the field.
struct Fields {
    const Json& j;
    std::string error{};

    [[nodiscard]] const Json* get(std::string_view key, Json::Kind kind, bool required) {
        const Json* v = j.find(key);
        if (v == nullptr) {
            if (required && error.empty()) {
                error = std::format("field \"{}\" is missing", key);
            }
            return nullptr;
        }
        if (v->kind() != kind) {
            if (error.empty()) {
                error = std::format("field \"{}\" has the wrong type", key);
            }
            return nullptr;
        }
        return v;
    }
    [[nodiscard]] std::int64_t integer(std::string_view key, std::int64_t fallback, bool required = false) {
        const Json* v = get(key, Json::Kind::number, required);
        return v != nullptr ? v->as_int(fallback) : fallback;
    }
    [[nodiscard]] std::string text(std::string_view key, bool required = false) {
        const Json* v = get(key, Json::Kind::string, required);
        return v != nullptr ? v->as_string() : std::string{};
    }
    [[nodiscard]] bool flag(std::string_view key, bool fallback = false) {
        const Json* v = get(key, Json::Kind::boolean, false);
        return v != nullptr ? v->as_bool(fallback) : fallback;
    }
};

std::filesystem::path utf8_path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

bool inside(std::int64_t x, std::int64_t y) {
    return x >= 0 && y >= 0 && sim::transport::MapLayers::inside(static_cast<int>(x), static_cast<int>(y));
}

// The cells of the line a..b (Bresenham), both ends included.
std::vector<Point> line_cells(Point a, Point b) {
    std::vector<Point> out;
    const int dx = std::abs(b.x - a.x);
    const int dy = -std::abs(b.y - a.y);
    const int sx = a.x < b.x ? 1 : -1;
    const int sy = a.y < b.y ? 1 : -1;
    int err = dx + dy;
    for (Point p = a;;) {
        out.push_back(p);
        if (p.x == b.x && p.y == b.y) {
            break;
        }
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            p.x += sx;
        }
        if (e2 <= dx) {
            err += dx;
            p.y += sy;
        }
    }
    return out;
}

// The effect of a left (or, with `remove`, right) click at `cell` of the current tool, as ui_map_input does it.
// Returns the refusal, empty when it worked.
std::string click(EditorShell& s, Point cell, bool remove, bool over = false) {
    s.set_cursor(cell);
    const bool town_brush = s.tool() == Tool::tower && s.tower_tool().town_surface().has_value();
    bool ok = true;
    switch (s.tool()) {
        case Tool::select:
            OA4_LOG_INFO("editor.script", "select ({}, {}): {}", cell.x, cell.y, s.cell_text(cell));
            return {};
        case Tool::height:
            s.stroke_terrain(cell, remove);
            break;
        case Tool::ground:
        case Tool::building:
            if (remove) {
                if (s.tool() == Tool::ground) {
                    s.pick_ground(cell);
                } else {
                    s.demolish(cell);
                }
            } else {
                s.begin_stroke(s.tool() == Tool::ground ? "paint ground" : "place building");
                s.paint(cell, over);
                s.end_stroke();
            }
            break;
        case Tool::tower:
            if (town_brush) {
                if (remove) {
                    s.clear_town(cell);
                } else {
                    s.begin_stroke("paint town");
                    s.paint(cell);
                    s.end_stroke();
                }
            } else {
                ok = s.tower_click(cell, remove);
            }
            break;
        case Tool::vehicle:
            ok = s.vehicle_click(cell, remove);
            break;
        case Tool::super_project:
            ok = s.super_project_click(cell, remove);
            break;
        case Tool::rail:
        case Tool::road:
        case Tool::station:
        case Tool::demolish:
            ok = s.transport_click(cell, remove);
            break;
        case Tool::scenario:
            return "the scenario tool has no map click";
    }
    return ok ? std::string{} : s.status();
}

// The click's meaning from its fields: "button" (left, right), "ctrl", "shift" and the older "remove" (= Ctrl).
struct ClickFields {
    bool remove = false;
    bool over = false;
    std::string error{};
};
ClickFields click_fields(Fields& f) {
    const std::string button = f.text("button");
    if (!button.empty() && button != "left" && button != "right") {
        return {.error = std::format("button must be left or right, got \"{}\"", button)};
    }
    const ClickIntent intent =
        click_intent(button == "right" ? Button::right : Button::left,
                     {.ctrl = f.flag("ctrl") || f.flag("remove"), .shift = f.flag("shift"), .alt = f.flag("alt")});
    if (intent.legacy) {
        OA4_LOG_DEBUG("editor.script", "old key used: the right button removes; the game's key is Ctrl + click");
    }
    return {.remove = intent.secondary, .over = intent.over};
}

std::string drag(EditorShell& s, Point a, Point b, bool remove) {
    s.set_cursor(b);
    switch (s.tool()) {
        case Tool::rail:
        case Tool::road:
        case Tool::station:
        case Tool::demolish:
            if (s.transport_tool().drags(s.tool())) {
                return s.transport_drag(a, b, remove) ? std::string{} : s.status();
            }
            return click(s, a, remove);
        case Tool::height:
        case Tool::ground:
        case Tool::building:
        case Tool::tower: {
            if (remove || (s.tool() == Tool::tower && !s.tower_tool().town_surface())) {
                return "a drag with this tool needs a brush choice and the left button";
            }
            // One stroke along the line, one undo step (the mouse's press, move, release).
            s.begin_stroke(s.tool() == Tool::height ? "terrain" : "paint");
            for (const Point& p : line_cells(a, b)) {
                if (s.tool() == Tool::height) {
                    s.stroke_terrain(p, false);
                } else {
                    s.paint(p);
                }
            }
            s.end_stroke();
            return {};
        }
        default:
            return click(s, a, remove);
    }
}

// pick: the tile `index` of a choice list, what a click on its picture does.
std::string pick(EditorShell& s, Fields& f) {
    const std::string list = f.text("list", true);
    const int index = static_cast<int>(f.integer("index", 0, true));
    if (!f.error.empty()) {
        return f.error;
    }
    editor::Document* doc = s.document();
    if (doc == nullptr) {
        return "no map is open";
    }
    const Lang lang = s.language();
    const std::string where = std::format("list \"{}\" index {}", list, index);
    auto pick_from = [&](const std::vector<Choice>& choices, auto&& apply) -> std::string {
        if (index < 0 || static_cast<std::size_t>(index) >= choices.size()) {
            return std::format("{}: the list has {} entries", where, choices.size());
        }
        const Choice& c = choices[static_cast<std::size_t>(index)];
        if (!c.enabled) {
            return std::format("{} ('{}') is not available", where, c.name);
        }
        apply(c.value);
        OA4_LOG_INFO("editor.script", "picked {} = '{}' (value {})", where, c.name, c.value);
        return {};
    };
    TransportSettings& ts = s.transport_tool().settings();
    if (list == "ground" || list == "stage") {
        if (!s.catalogue().pick_ground(index, list == "stage", lang)) {
            return std::format("{}: no such entry", where);
        }
        return {};
    }
    if (list == "building") {
        const int group = static_cast<int>(f.integer("group", 0));
        if (!f.error.empty()) {
            return f.error;
        }
        const auto groups = building_groups(doc->city(), ts.strictness, lang);
        if (!s.catalogue().pick_building(groups, group, index)) {
            return std::format("{} group {}: no such entry ({} groups)", where, group, groups.size());
        }
        return {};
    }
    if (list == "town") {
        return pick_from(town_choices(lang, s.expert(), s.tower_tool().settings().target + 1),
                         [&](std::int32_t v) { s.tower_tool().choose(v); });
    }
    if (list == "station" || list == "stop") {
        const bool bus = list == "stop";
        return pick_from(station_choices(doc->network().tables, bus, lang),
                         [&](std::int32_t v) { (bus ? ts.stop_type : ts.station_type) = v; });
    }
    if (list == "slope") {
        return pick_from(slope_choices(s.tool() == Tool::road, lang), [&](std::int32_t v) { ts.slope_variant = v; });
    }
    if (list == "piece") {
        return pick_from(piece_choices(lang), [&](std::int32_t v) { ts.piece = v; });
    }
    if (list == "project") {
        return pick_from(super_project_choices(doc->network().tables, lang),
                         [&](std::int32_t v) { s.super_project_tool().settings().project = v; });
    }
    if (list == "direction") {
        return pick_from(super_direction_choices(lang),
                         [&](std::int32_t v) { s.super_project_tool().settings().flag = v; });
    }
    return std::format(
        "unknown list \"{}\" (ground, stage, building, town, station, stop, slope, piece, project, "
        "direction)",
        list);
}

// key: a key press as the editor reads it: "key" is a letter or digit, F1..F9, PageUp, PageDown, Escape, [ or ], plus
// "ctrl", "shift", "alt". A key with no binding fails the step.
std::string key_step(EditorShell& s, Fields& f) {
    const std::string name = f.text("key", true);
    if (!f.error.empty()) {
        return f.error;
    }
    Chord chord{.ctrl = f.flag("ctrl"), .shift = f.flag("shift"), .alt = f.flag("alt")};
    if (name.size() == 1 && std::isalnum(static_cast<unsigned char>(name[0])) != 0) {
        chord.key = static_cast<std::uint16_t>(std::toupper(static_cast<unsigned char>(name[0])));
    } else if (name == "[" || name == "]") {
        chord.key = static_cast<std::uint16_t>(name[0]);
    } else if (name.size() == 2 && name[0] == 'F' && name[1] >= '1' && name[1] <= '9') {
        chord.key = static_cast<std::uint16_t>(0x100 + (name[1] - '0'));
    } else if (name == "PageUp") {
        chord.key = Chord::page_up;
    } else if (name == "PageDown") {
        chord.key = Chord::page_down;
    } else if (name == "Escape") {
        chord.key = Chord::escape;
    } else {
        return std::format("unknown key \"{}\" (a letter or digit, F1..F9, PageUp, PageDown, Escape, [ ])", name);
    }
    return s.key_press(chord) ? std::string{} : std::format("key {} has no binding", name);
}

std::string expect(EditorShell& s, Fields& f) {
    if (const Json* t = f.get("tool", Json::Kind::string, false)) {
        const auto it = std::ranges::find(kToolNames, t->as_string(), &ToolName::name);
        if (it == kToolNames.end() || it->tool != s.tool()) {
            return std::format("expected tool {}, the current tool is {}", t->as_string(),
                               std::ranges::find(kToolNames, s.tool(), &ToolName::tool)->name);
        }
    }
    if (const Json* b = f.get("brush", Json::Kind::number, false); b != nullptr && b->as_int() != s.brush()) {
        return std::format("expected brush {}, it is {}", b->as_int(), s.brush());
    }
    if (const Json* d = f.get("dirty", Json::Kind::boolean, false)) {
        const bool dirty = s.document() != nullptr && s.document()->dirty();
        if (d->as_bool() != dirty) {
            return std::format("expected dirty={}, it is {}", d->as_bool(), dirty);
        }
    }
    if (const Json* z = f.get("zoom", Json::Kind::number, false); z != nullptr && z->as_int() != s.view().zoom()) {
        return std::format("expected zoom {}, it is {}", z->as_int(), s.view().zoom());
    }
    if (const Json* v = f.j.find("level")) {
        const std::optional<std::int32_t> want =
            v->kind() == Json::Kind::null ? std::nullopt
                                          : std::optional<std::int32_t>{static_cast<std::int32_t>(v->as_int())};
        if (want != s.working_level()) {
            return std::format("expected working level {}, it is {}",
                               want ? std::to_string(*want) : std::string{"surface"},
                               s.working_level() ? std::to_string(*s.working_level()) : std::string{"surface"});
        }
    }
    if (const Json* h = f.get("help", Json::Kind::boolean, false); h != nullptr && h->as_bool() != s.help_open()) {
        return std::format("expected help open={}, it is {}", h->as_bool(), s.help_open());
    }
    if (const Json* name = f.get("tooltip", Json::Kind::string, false)) {
        // The tool button's tooltip (name, effect, key); "contains" must be in it.
        const auto it = std::ranges::find(kToolNames, name->as_string(), &ToolName::name);
        if (it == kToolNames.end()) {
            return std::format("unknown tool \"{}\" for the tooltip", name->as_string());
        }
        const std::string tip = s.tool_tooltip(it->tool);
        const std::string want = f.text("contains");
        if (tip.empty() || tip.find(want) == std::string::npos) {
            return std::format("the tooltip of {} is \"{}\", expected it to contain \"{}\"", name->as_string(), tip,
                               want);
        }
    }
    if (const Json* t = f.get("status", Json::Kind::string, false);
        t != nullptr && s.status().find(t->as_string()) == std::string::npos) {
        return std::format("expected status containing \"{}\", it is \"{}\"", t->as_string(), s.status());
    }
    return f.error;
}

}  // namespace

std::optional<Script> parse_script(std::string_view text, std::string& error) {
    Script script;
    std::size_t line_no = 0;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        ++line_no;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            line.remove_prefix(1);
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        try {
            Json j = Json::parse(line);
            if (!j.is_object() || (j.find("do") == nullptr && j.find("cmd") == nullptr)) {
                error = std::format("line {}: an object with \"do\" or \"cmd\" is expected", line_no);
                return std::nullopt;
            }
            script.steps.push_back({.line = line_no, .json = std::move(j)});
        } catch (const formats::FormatError& e) {
            error = std::format("line {}: {}", line_no, e.what());
            return std::nullopt;
        }
    }
    return script;
}

std::string run_script_step(EditorShell& s, ScriptHost& host, const ScriptStep& step) {
    Fields f{step.json};
    if (step.json.find("cmd") != nullptr) {
        std::string error;
        const auto c = editor::from_json(step.json, error);
        if (!c) {
            return error;
        }
        const bool ok = s.run_panel_command(*c, std::format("script {}", editor::name(*c)));
        return ok || f.flag("allow_refusal") ? std::string{} : s.status();
    }
    const std::string what = f.text("do", true);
    if (!f.error.empty()) {
        return f.error;
    }
    const bool allow_refusal = f.flag("allow_refusal");
    auto cell = [&](std::string_view kx, std::string_view ky) -> std::optional<Point> {
        const std::int64_t x = f.integer(kx, 0, true);
        const std::int64_t y = f.integer(ky, 0, true);
        if (!f.error.empty()) {
            return std::nullopt;
        }
        if (!inside(x, y)) {
            f.error = std::format("cell ({}, {}) is outside the map", x, y);
            return std::nullopt;
        }
        return Point{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)};
    };
    std::string result;
    if (what == "tool") {
        const std::string name = f.text("name", true);
        const auto it = std::ranges::find(kToolNames, name, &ToolName::name);
        if (!f.error.empty()) {
            return f.error;
        }
        if (it == kToolNames.end()) {
            return std::format("unknown tool \"{}\"", name);
        }
        s.set_tool(it->tool);
        if (s.tool() != it->tool) {
            return std::format("tool \"{}\" is not available yet", name);
        }
    } else if (what == "brush") {
        s.set_brush(static_cast<std::int32_t>(f.integer("size", 1, true)));
    } else if (what == "level") {
        const Json* v = step.json.find("level");
        if (v == nullptr) {
            return "field \"level\" is missing";
        }
        s.set_working_level(v->kind() == Json::Kind::null
                                ? std::nullopt
                                : std::optional<std::int32_t>{static_cast<std::int32_t>(v->as_int())});
    } else if (what == "mode") {
        s.set_expert(f.flag("expert"));
    } else if (what == "lang") {
        const std::string l = f.text("lang", true);
        if (l != "de" && l != "en") {
            return f.error.empty() ? std::format("lang must be de or en, got \"{}\"", l) : f.error;
        }
        s.set_language(l == "de" ? Lang::de : Lang::en);
    } else if (what == "scale") {
        s.set_ui_scale(static_cast<int>(f.integer("percent", 0, true)));
    } else if (what == "pick") {
        result = pick(s, f);
    } else if (what == "click") {
        const ClickFields how = click_fields(f);
        if (!how.error.empty()) {
            return how.error;
        }
        if (const auto p = cell("x", "y")) {
            result = click(s, *p, how.remove, how.over);
        }
    } else if (what == "drag") {
        const auto a = cell("x", "y");
        const auto b = a ? cell("x2", "y2") : std::nullopt;
        const ClickFields how = click_fields(f);
        if (!how.error.empty()) {
            return how.error;
        }
        if (a && b) {
            result = drag(s, *a, *b, how.remove);
        }
    } else if (what == "key") {
        result = key_step(s, f);
    } else if (what == "wheel") {
        const std::int64_t delta = f.integer("delta", 0, true);
        if (f.error.empty() && delta == 0) {
            return "\"delta\" must be +1 (up) or -1 (down)";
        }
        s.wheel(delta > 0 ? 1 : -1, {.ctrl = f.flag("ctrl"), .shift = f.flag("shift"), .alt = f.flag("alt")});
    } else if (what == "undo" || what == "redo") {
        if (!(what == "undo" ? s.undo() : s.redo())) {
            result = std::format("nothing to {}", what);
        }
    } else if (what == "panel") {
        const std::string name = f.text("name", true);
        if (f.error.empty() && !s.focus_panel(name)) {
            return std::format("unknown panel \"{}\" (tools, inspector, catalogue, validation, history)", name);
        }
    } else if (what == "frames") {
        host.wait_frames(static_cast<std::uint64_t>(std::max<std::int64_t>(f.integer("n", 1), 0)));
    } else if (what == "shot") {
        const std::string file = f.text("file", true);
        if (f.error.empty() && !host.shot(utf8_path(file), f.flag("window"))) {
            return std::format("screenshot {} cannot be taken here", file);
        }
    } else if (what == "expect") {
        return expect(s, f);
    } else if (what == "generate" || what == "generate_dialog") {
        // "params": the generator's parameter object (mapgen/params.hpp); generate needs a seed, the dialog draws one.
        const Json* p = step.json.find("params");
        const auto parsed = mapgen::from_json(p != nullptr ? *p : Json::object());
        if (!parsed.ok()) {
            return std::format("params: {}", parsed.errors.front());
        }
        if (what == "generate_dialog") {
            s.generate_dialog().open(parsed.params);
        } else if (!parsed.params.seed) {
            return "params: \"seed\" is missing";
        } else if (!s.generate_map(parsed.params)) {
            result = s.status();
        }
    } else if (what == "generate_run") {
        if (!s.generate_dialog().start()) {
            result = s.generate_dialog().error().empty() ? "the dialog cannot start (busy or invalid form)"
                                                         : s.generate_dialog().error();
        }
    } else if (what == "generate_accept") {
        if (!s.accept_generated()) {
            result = s.status();
        }
    } else if (what == "save_as") {
        const std::string folder = f.text("folder", true);
        if (f.error.empty() && !s.save_as(utf8_path(folder))) {
            result = std::format("save as {} failed: {}", folder, s.status());
        }
    } else {
        return std::format("unknown step \"{}\"", what);
    }
    if (!f.error.empty()) {
        return f.error;
    }
    return allow_refusal ? std::string{} : result;
}

}  // namespace oa4::editor_ui
