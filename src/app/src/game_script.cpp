#include "oa4/app/game_script.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <format>
#include <utility>

#include "oa4/app/game_app.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/diagram.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::app {

namespace {

using render::Point;
using save::Json;

constexpr std::int64_t kMaxWaitFrames = 10'000'000;
constexpr std::uint64_t kMaxDayFrames = 2'000'000;  // wait_days gives up after this many frames

// Typed field access; every failure names the field. finish() rejects fields no step reads (typos).
struct Fields {
    const Json& j;
    std::string error{};
    std::vector<std::string> used{"do"};

    [[nodiscard]] const Json* get(std::string_view key, Json::Kind kind, bool required) {
        used.emplace_back(key);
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
    [[nodiscard]] std::optional<std::int64_t> opt_int(std::string_view key) {
        const Json* v = get(key, Json::Kind::number, false);
        return v != nullptr ? std::optional<std::int64_t>{v->as_int()} : std::nullopt;
    }
    [[nodiscard]] std::int64_t integer(std::string_view key, std::int64_t fallback, bool required = false) {
        const Json* v = get(key, Json::Kind::number, required);
        return v != nullptr ? v->as_int(fallback) : fallback;
    }
    [[nodiscard]] std::string text(std::string_view key, std::string fallback = {}, bool required = false) {
        const Json* v = get(key, Json::Kind::string, required);
        return v != nullptr ? v->as_string() : fallback;
    }
    [[nodiscard]] std::optional<bool> opt_flag(std::string_view key) {
        const Json* v = get(key, Json::Kind::boolean, false);
        return v != nullptr ? std::optional<bool>{v->as_bool()} : std::nullopt;
    }
    [[nodiscard]] std::string finish() {
        if (!error.empty()) {
            return error;
        }
        for (const std::string& k : j.keys()) {
            if (std::ranges::find(used, k) == used.end()) {
                return std::format("unknown field \"{}\"", k);
            }
        }
        return {};
    }
};

struct KeyCode {
    platform::Scancode scancode = 0;
    platform::Keycode keycode = 0;
};

constexpr platform::Keycode kNonPrintable = 0x40000000;
constexpr KeyCode scan_key(platform::Scancode sc) {
    return {sc, kNonPrintable | sc};
}

// SDL scancodes (USB HID usage ids) and keycodes of the keys a script may press.
std::optional<KeyCode> key_code(std::string name) {
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'a' && c <= 'z') {
            return KeyCode{static_cast<platform::Scancode>(4 + (c - 'a')), static_cast<platform::Keycode>(c)};
        }
        if (c >= '1' && c <= '9') {
            return KeyCode{static_cast<platform::Scancode>(30 + (c - '1')), static_cast<platform::Keycode>(c)};
        }
        if (c == '0') {
            return KeyCode{39, '0'};
        }
    }
    if (name.size() >= 2 && name.size() <= 3 && name[0] == 'f') {
        int n = 0;
        for (std::size_t i = 1; i < name.size(); ++i) {
            if (name[i] < '0' || name[i] > '9') {
                return std::nullopt;
            }
            n = n * 10 + (name[i] - '0');
        }
        if (n >= 1 && n <= 12) {
            return scan_key(static_cast<platform::Scancode>(58 + n - 1));
        }
        return std::nullopt;
    }
    struct Named {
        std::string_view name;
        KeyCode code;
    };
    static constexpr std::array<Named, 28> kNamed{
        {{"enter", {40, 0x0D}},    {"escape", {41, 0x1B}},   {"esc", {41, 0x1B}},        {"backspace", {42, 0x08}},
         {"tab", {43, 0x09}},      {"space", {44, 0x20}},    {"minus", {45, '-'}},       {"equals", {46, '='}},
         {"plus", {46, '+'}},      {"delete", {76, 0x7F}},   {"insert", scan_key(73)},   {"home", scan_key(74)},
         {"pageup", scan_key(75)}, {"end", scan_key(77)},    {"pagedown", scan_key(78)}, {"right", scan_key(79)},
         {"left", scan_key(80)},   {"down", scan_key(81)},   {"up", scan_key(82)},       {"ctrl", scan_key(224)},
         {"shift", scan_key(225)}, {"alt", scan_key(226)},   {"lctrl", scan_key(224)},   {"lshift", scan_key(225)},
         {"lalt", scan_key(226)},  {"rctrl", scan_key(228)}, {"rshift", scan_key(229)},  {"ralt", scan_key(230)}}};
    for (const Named& n : kNamed) {
        if (n.name == name) {
            return n.code;
        }
    }
    return std::nullopt;
}

struct Modifier {
    KeyCode key;
    std::uint16_t bit = 0;
};

// "mods": ["ctrl", "shift", "alt"].
std::vector<Modifier> modifiers(Fields& f) {
    std::vector<Modifier> out;
    const Json* v = f.get("mods", Json::Kind::array, false);
    if (v == nullptr) {
        return out;
    }
    for (const Json& m : v->items()) {
        const std::string name = m.kind() == Json::Kind::string ? m.as_string() : std::string{};
        if (name == "ctrl") {
            out.push_back({scan_key(224), platform::mods::ctrl});
        } else if (name == "shift") {
            out.push_back({scan_key(225), platform::mods::shift});
        } else if (name == "alt") {
            out.push_back({scan_key(226), platform::mods::alt});
        } else if (f.error.empty()) {
            f.error = std::format("unknown modifier \"{}\" (ctrl, shift, alt)", name);
        }
    }
    return out;
}

std::uint16_t mask_of(const std::vector<Modifier>& mods) {
    std::uint16_t mask = 0;
    for (const Modifier& m : mods) {
        mask = static_cast<std::uint16_t>(mask | m.bit);
    }
    return mask;
}

platform::Event key_event(KeyCode code, bool down, std::uint16_t mods) {
    return platform::KeyEvent{
        .down = down, .repeat = false, .scancode = code.scancode, .keycode = code.keycode, .mods = mods};
}

platform::Event motion(Point w) {
    return platform::MouseMotionEvent{.x = static_cast<float>(w.x), .y = static_cast<float>(w.y)};
}

platform::Event button(platform::MouseButton b, bool down, Point w) {
    return platform::MouseButtonEvent{
        .down = down, .button = b, .clicks = 1, .x = static_cast<float>(w.x), .y = static_cast<float>(w.y)};
}

// The window pixel in the middle of canvas pixel `p` (so window_to_canvas gives `p` back at every scale).
std::string to_window(const PointerMapping& m, Point p, Point& out) {
    if (m.focus_view) {
        return "a focus view (a full-screen picture or video) is up: the canvas is not shown as it is";
    }
    const render::Rect d = m.where.dest;
    if (d.w <= 0 || d.h <= 0 || m.where.logical.w <= 0 || m.where.logical.h <= 0) {
        return "the window has no canvas area";
    }
    if (p.x < 0 || p.y < 0 || p.x >= m.where.logical.w || p.y >= m.where.logical.h) {
        return std::format("canvas pixel ({}, {}) is outside the {}x{} canvas", p.x, p.y, m.where.logical.w,
                           m.where.logical.h);
    }
    out = {d.x + (2 * p.x + 1) * d.w / (2 * m.where.logical.w), d.y + (2 * p.y + 1) * d.h / (2 * m.where.logical.h)};
    return {};
}

// The canvas pixel of map cell (x, y) in split view `view`: the middle of its diamond (on the working plane `level`
// when given, else on the ground), where the tools pick it.
// `visible` (when given) receives whether the point lies inside the view; the point is computed either way, and
// without `visible` a cell outside the view is an error.
std::string cell_to_canvas(GameApp& app, std::int64_t x, std::int64_t y, std::optional<std::int64_t> level,
                           std::int64_t view, Point& out, bool* visible = nullptr) {
    if (app.session() == nullptr) {
        return "no game is running";
    }
    if (x < 0 || y < 0 || x >= 128 || y >= 128) {
        return std::format("cell ({}, {}) is outside the map", x, y);
    }
    if (view < 0 || view >= app.map_views()) {
        return std::format("view {}: only {} map view(s) are shown", view, app.map_views());
    }
    if (app.map_magnify() != 1) {
        return "cell positions need the map at magnification 1";
    }
    if (level && (*level < 0 || *level > 15)) {
        return std::format("level {} is outside 0..15", *level);
    }
    const world::MapData map = app.session()->map_data();
    const render::MapViewport viewport = app.map_window_viewport(static_cast<int>(view));
    const render::Diamond d =
        render::cell_diamond(viewport, map.files().mh, {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)},
                             level ? std::optional<std::int32_t>{static_cast<std::int32_t>(*level)} : std::nullopt);
    out = {d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
    const bool inside = app.map_window_rect(static_cast<int>(view)).contains(out);
    if (visible != nullptr) {
        *visible = inside;
        return {};
    }
    if (!inside) {
        return std::format("cell ({}, {}) is not in view {} (camera {}, {})", x, y, view, viewport.cell_x,
                           viewport.cell_y);
    }
    return {};
}

// A position: canvas pixels (`<prefix>x`, `<prefix>y`) or a map cell (`<prefix>cell_x`, `<prefix>cell_y`). `out` stays
// empty when none is given. False with `error` set when it is wrong.
bool position(Fields& f, GameApp& app, std::string_view prefix, std::optional<Point>& out, std::string& error) {
    const auto px = f.opt_int(std::format("{}x", prefix));
    const auto py = f.opt_int(std::format("{}y", prefix));
    const auto cx = f.opt_int(std::format("{}cell_x", prefix));
    const auto cy = f.opt_int(std::format("{}cell_y", prefix));
    const auto level = f.opt_int("level");
    const std::int64_t view = f.integer("view", 0);
    if (!f.error.empty()) {
        error = f.error;
        return false;
    }
    if (px || py) {
        if (!px || !py || cx || cy) {
            error = std::format("give \"{0}x\" and \"{0}y\", or \"{0}cell_x\" and \"{0}cell_y\"", prefix);
            return false;
        }
        out = Point{static_cast<std::int32_t>(*px), static_cast<std::int32_t>(*py)};
    } else if (cx || cy) {
        if (!cx || !cy) {
            error = std::format("give both \"{0}cell_x\" and \"{0}cell_y\"", prefix);
            return false;
        }
        Point p;
        // A drag end may lie outside the view (the hidden edge band): only the canvas has to hold the pixel, which
        // the caller's mapping checks.
        bool in_view = false;
        error = cell_to_canvas(app, *cx, *cy, level, view, p, prefix.empty() ? nullptr : &in_view);
        if (!error.empty()) {
            return false;
        }
        out = p;
    }
    return true;
}

std::uint32_t date_key(const sim::GameState& s) {
    return (static_cast<std::uint32_t>(s.year) << 16U) | (static_cast<std::uint32_t>(s.month) << 8U) | s.day;
}

// Open water: the water sprite (0x34 / 0x35) on any level of the cell (the map editor's analysis, #71).
bool cell_is_water(const sim::transport::MapLayers& map, int x, int y) {
    for (int lv = 0; lv < 16; ++lv) {
        const std::uint8_t s = map.cell_sprite(x, y, lv);
        if (s == 0x34 || s == 0x35) {
            return true;
        }
    }
    return false;
}

// The stops of vehicle `slot`'s schedule (AS or SB indices, in diagram order); empty without a diagram.
std::vector<int> vehicle_stops(const sim::transport::Network& net, const sim::GameState& st, unsigned slot) {
    std::vector<int> out;
    const sim::transport::Diagram d = sim::transport::schedule_diagram(net, st.hour, st.sub_tick, slot);
    for (const sim::transport::DiagramRow& r : d.rows) {
        out.push_back(r.station);
    }
    return out;
}

// One line about vehicle `slot` for query: record fields and the schedule's stops.
std::string vehicle_text(const sim::transport::Network& net, const sim::GameState& st, unsigned slot) {
    namespace tr = sim::transport;
    const tr::Vehicle& v = net.vehicles[slot];
    if (v.model == 0) {
        return std::format("vehicle {}: empty slot", slot);
    }
    const tr::Car& h = v.cars[0];
    std::string stops;
    for (const int s : vehicle_stops(net, st, slot)) {
        stops += std::format(" {}", s);
    }
    return std::format(
        "vehicle {}: model {} flags {:#04x} (on_map {} outside {} reversed {} freight {}) head ({}, {}, level {}) cars "
        "{} load {} countdown {} last stop ({}, {}) state {} station {} stops [{} ]",
        slot, v.model, v.flags, v.on_map(), (v.flags & tr::kFlagOutside) != 0, (v.flags & tr::kFlagReversed) != 0,
        (v.flags & tr::kFlagFreight) != 0, h.x, h.y, h.level & 0x0F, v.cars_n, v.load, v.countdown, v.last_x, v.last_y,
        v.state, v.station, stops);
}

// The non-empty track pieces (levels 0..11) in the w x h cells from (x, y); `level` < 0 = every level. `text` (when
// given) receives one "(x, y) level L piece P" entry per piece.
std::int64_t count_pieces(const sim::transport::MapLayers& map, int x, int y, int w, int h, int level,
                          std::string* text = nullptr) {
    std::int64_t n = 0;
    for (int cy = y; cy < y + h; ++cy) {
        for (int cx = x; cx < x + w; ++cx) {
            for (int lv = 0; lv < 12; ++lv) {
                const std::uint8_t t = map.track_sprite(cx, cy, lv);
                if ((level >= 0 && lv != level) || t == sim::transport::kNoSprite || !map.inside(cx, cy)) {
                    continue;
                }
                ++n;
                if (text != nullptr) {
                    *text += std::format(" ({}, {}) level {} piece {};", cx, cy, lv, t);
                }
            }
        }
    }
    return n;
}

std::string check_int(std::string_view what, std::int64_t want, std::int64_t have) {
    return want == have ? std::string{} : std::format("expected {} {}, it is {}", what, want, have);
}

}  // namespace

std::optional<GameScript> parse_game_script(std::string_view text, std::string name, std::string& error) {
    GameScript script{.name = std::move(name), .steps = {}};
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
            const Json* what = j.is_object() ? j.find("do") : nullptr;
            if (what == nullptr || what->kind() != Json::Kind::string) {
                error = std::format("{}:{}: an object with a \"do\" string is expected", script.name, line_no);
                return std::nullopt;
            }
            script.steps.push_back({.line = line_no, .json = std::move(j)});
        } catch (const formats::FormatError& e) {
            error = std::format("{}:{}: {}", script.name, line_no, e.what());
            return std::nullopt;
        }
    }
    return script;
}

GameScriptRunner::GameScriptRunner(GameScript script, GameApp& app, GameScriptHost& host)
    : script_(std::move(script)), app_(app), host_(host) {}

void GameScriptRunner::fail(const GameScriptStep& step, const std::string& what) {
    error_ = std::format("{}:{}: {}", script_.name, step.line, what);
    state_ = State::failed;
    OA4_LOG_ERROR("game_script", "{}", error_);
}

GameScriptRunner::State GameScriptRunner::pump() {
    while (state_ == State::running) {
        if (wait_frames_ > 0 || days_left_ > 0) {
            return state_;
        }
        if (!actions_.empty()) {
            Action a = std::move(actions_.front());
            actions_.pop_front();
            if (a.event) {
                host_.inject(*a.event);
            }
            wait_frames_ = a.frames;
            continue;
        }
        if (next_ >= script_.steps.size()) {
            state_ = State::done;
            OA4_LOG_INFO("game_script", "{}: all {} steps ran", script_.name, script_.steps.size());
            break;
        }
        const GameScriptStep& step = script_.steps[next_++];
        OA4_LOG_INFO("game_script", "{}:{}: {}", script_.name, step.line, step.json.dump(false));
        std::string result;
        try {
            result = run_step(step);
        } catch (const std::exception& e) {
            result = std::format("exception: {}", e.what());
        }
        if (!result.empty()) {
            fail(step, result);
        }
    }
    return state_;
}

void GameScriptRunner::frame_done() {
    if (wait_frames_ > 0) {
        --wait_frames_;
    }
    if (days_left_ == 0) {
        return;
    }
    const GameSession* s = app_.session();
    if (s == nullptr) {
        days_left_ = 0;
        return;
    }
    if (const std::uint32_t now = date_key(s->state()); now != last_date_) {
        last_date_ = now;
        --days_left_;
    }
    if (days_left_ > 0 && ++days_frames_ > kMaxDayFrames) {
        fail(script_.steps[next_ - 1], std::format("wait_days: {} day(s) still to go after {} frames (speed {})",
                                                   days_left_, kMaxDayFrames, app_.settings().speed));
        days_left_ = 0;
    }
}

std::string GameScriptRunner::run_step(const GameScriptStep& step) {
    Fields f{step.json};
    std::string what = f.text("do", {}, true);
    // click_cell / drag_cells / move_cell: the same steps, the position must be a map cell.
    bool cells_only = false;
    if (what == "click_cell" || what == "drag_cells" || what == "move_cell") {
        cells_only = true;
        what = what == "click_cell" ? "click" : (what == "drag_cells" ? "drag" : "move");
        if (step.json.find("x") != nullptr || step.json.find("y") != nullptr) {
            return "this step takes map cells (\"cell_x\", \"cell_y\"), not canvas pixels";
        }
    }
    const auto push = [this](std::optional<platform::Event> e, std::uint32_t frames) {
        actions_.push_back({std::move(e), frames});
    };
    // Modifier keys go down in order and come up in reverse around the other events.
    const auto press_mods = [&](const std::vector<Modifier>& mods) {
        std::uint16_t held = 0;
        for (const Modifier& m : mods) {
            held = static_cast<std::uint16_t>(held | m.bit);
            push(key_event(m.key, true, held), 0);
        }
    };
    const auto release_mods = [&](const std::vector<Modifier>& mods) {
        std::uint16_t held = mask_of(mods);
        for (auto it = mods.rbegin(); it != mods.rend(); ++it) {
            held = static_cast<std::uint16_t>(held & ~it->bit);
            push(key_event(it->key, false, held), 0);
        }
    };
    const auto button_of = [](const std::string& name, platform::MouseButton& out) -> std::string {
        if (name == "left") {
            out = platform::MouseButton::left;
        } else if (name == "right") {
            out = platform::MouseButton::right;
        } else if (name == "middle") {
            out = platform::MouseButton::middle;
        } else {
            return std::format("unknown button \"{}\" (left, right, middle)", name);
        }
        return {};
    };

    if (what == "key") {
        const std::string name = f.text("name", {}, true);
        const std::string action = f.text("action", "tap");
        const std::vector<Modifier> mods = modifiers(f);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        const auto code = key_code(name);
        if (!code) {
            return std::format("unknown key \"{}\"", name);
        }
        if (action != "tap" && action != "down" && action != "up") {
            return std::format("unknown action \"{}\" (tap, down, up)", action);
        }
        const std::uint16_t mask = mask_of(mods);
        if (action == "up") {
            push(key_event(*code, false, mask), 1);
            return {};
        }
        press_mods(mods);
        push(key_event(*code, true, mask), 1);
        if (action == "tap") {
            push(key_event(*code, false, mask), 0);
            release_mods(mods);
            push({}, 1);
        }
        return {};
    }
    if (what == "click" || what == "drag" || what == "move") {
        std::optional<Point> from;
        std::optional<Point> to;
        std::string error;
        if (!position(f, app_, "", from, error)) {
            return error;
        }
        if (what == "drag" && !position(f, app_, "to_", to, error)) {
            return error;
        }
        if (cells_only && (step.json.find("to_x") != nullptr || step.json.find("to_y") != nullptr)) {
            return "this step takes map cells (\"to_cell_x\", \"to_cell_y\"), not canvas pixels";
        }
        const std::string button_name = f.text("button", "left");
        const std::int64_t steps = f.integer("steps", 4);
        const std::vector<Modifier> mods = modifiers(f);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (!from) {
            return "a position is missing (\"x\"/\"y\" or \"cell_x\"/\"cell_y\")";
        }
        if (what == "drag" && !to) {
            return "the drag end is missing (\"to_x\"/\"to_y\" or \"to_cell_x\"/\"to_cell_y\")";
        }
        if (steps < 1 || steps > 1000) {
            return "\"steps\" must be 1..1000";
        }
        platform::MouseButton b{};
        if (const std::string e = button_of(button_name, b); !e.empty()) {
            return e;
        }
        Point wa;
        Point wb;
        if (const std::string e = to_window(host_.mapping(), *from, wa); !e.empty()) {
            return e;
        }
        if (to) {
            if (const std::string e = to_window(host_.mapping(), *to, wb); !e.empty()) {
                return e;
            }
        }
        press_mods(mods);
        push(motion(wa), 1);
        if (what != "move") {
            push(button(b, true, wa), 1);
            if (to) {
                for (std::int64_t i = 1; i < steps; ++i) {
                    push(motion({static_cast<std::int32_t>(wa.x + (wb.x - wa.x) * i / steps),
                                 static_cast<std::int32_t>(wa.y + (wb.y - wa.y) * i / steps)}),
                         1);
                }
                push(motion(wb), 1);
                push(button(b, false, wb), 1);
            } else {
                push(button(b, false, wa), 1);
            }
        }
        release_mods(mods);
        return {};
    }
    if (what == "wheel") {
        std::optional<Point> at;
        std::string error;
        if (!position(f, app_, "", at, error)) {
            return error;
        }
        const std::int64_t dx = f.integer("dx", 0);
        const std::int64_t dy = f.integer("dy", 0);
        const std::vector<Modifier> mods = modifiers(f);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (!at) {
            at = Point{host_.mapping().where.logical.w / 2, host_.mapping().where.logical.h / 2};
        }
        Point w;
        if (const std::string e = to_window(host_.mapping(), *at, w); !e.empty()) {
            return e;
        }
        press_mods(mods);
        push(motion(w), 1);
        push(platform::MouseWheelEvent{.dx = static_cast<float>(dx),
                                       .dy = static_cast<float>(dy),
                                       .x = static_cast<float>(w.x),
                                       .y = static_cast<float>(w.y)},
             1);
        release_mods(mods);
        return {};
    }
    if (what == "frames") {
        const std::int64_t n = f.integer("n", 0, true);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (n < 0 || n > kMaxWaitFrames) {
            return std::format("\"n\" must be 0..{}", kMaxWaitFrames);
        }
        push({}, static_cast<std::uint32_t>(n));
        return {};
    }
    if (what == "wait_days") {
        const std::int64_t n = f.integer("n", 0, true);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (n < 0 || n > 100'000) {
            return "\"n\" must be 0..100000";
        }
        if (app_.session() == nullptr) {
            return "no game is running";
        }
        days_left_ = static_cast<std::uint32_t>(n);
        days_frames_ = 0;
        last_date_ = date_key(app_.session()->state());
        return {};
    }
    if (what == "speed") {
        const std::int64_t v = f.integer("value", 0, true);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (v < 0 || v > 99) {
            return "\"value\" must be 0..99";
        }
        app_.set_speed(static_cast<int>(v));
        return {};
    }
    if (what == "press") {
        const std::int64_t code = f.integer("code", 0, true);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (code < 1 || code > 0xFFFF) {
            return "\"code\" must be an event code 1..65535";
        }
        app_.press(static_cast<std::uint16_t>(code));
        push({}, 1);
        return {};
    }
    if (what == "open_window") {
        const std::string name = f.text("name", {}, true);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (!app_.open_game_window(name)) {
            return std::format("window \"{}\" cannot be opened", name);
        }
        push({}, 1);
        return {};
    }
    if (what == "shot") {
        const std::string file = f.text("file", {}, true);
        const bool window = f.opt_flag("window").value_or(false);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        return host_.shot(std::filesystem::path(std::u8string(file.begin(), file.end())), window);
    }
    if (what == "save" || what == "load") {
        const std::int64_t slot = f.integer("slot", 0, true);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (slot < 1 || slot > 10) {
            return "\"slot\" must be 1..10";
        }
        const bool ok =
            what == "save" ? app_.save_slot(static_cast<unsigned>(slot)) : app_.load_slot(static_cast<unsigned>(slot));
        if (!ok) {
            return std::format("{} of slot {} failed (see the log)", what, slot);
        }
        push({}, 1);
        return {};
    }
    if (what == "mark") {
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (app_.session() == nullptr) {
            return "no game is running";
        }
        marked_cash_ = app_.session()->state().cash;
        return {};
    }
    if (what == "query") {
        // Writes what a script would otherwise probe for into the log (category game_script, level INFO).
        const std::string of = f.text("of", {}, true);
        const std::int64_t view = f.integer("view", 0);
        const auto cx = f.opt_int("cell_x");
        const auto cy = f.opt_int("cell_y");
        const auto level = f.opt_int("level");
        const auto slot = f.opt_int("slot");
        const auto w = f.integer("w", 1);
        const auto h = f.integer("h", 1);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        if (w < 1 || h < 1 || w > 128 || h > 128) {
            return "\"w\" and \"h\" must be 1..128";
        }
        if (view < 0 || view >= app_.map_views()) {
            return std::format("view {}: only {} map view(s) are shown", view, app_.map_views());
        }
        const render::MapViewport vp = app_.map_window_viewport(static_cast<int>(view));
        if (of == "camera") {
            OA4_LOG_INFO("game_script",
                         "camera view {}: cell ({}, {}) offset ({}, {}) zoom {} magnify {} views {} picked {}", view,
                         vp.cell_x, vp.cell_y, vp.scroll.x, vp.scroll.y, app_.map_zoom(), app_.map_magnify(),
                         app_.map_views(), app_.picked_view());
            return {};
        }
        if (of == "vehicle") {
            const GameSession* s = app_.session();
            if (s == nullptr || s->network() == nullptr) {
                return "no game with a transport model is running";
            }
            if (!slot || *slot < 0 || *slot >= static_cast<std::int64_t>(sim::transport::kAllSlots)) {
                return "a vehicle query needs \"slot\" 0..61";
            }
            OA4_LOG_INFO("game_script", "{}", vehicle_text(*s->network(), s->state(), static_cast<unsigned>(*slot)));
            return {};
        }
        if (of == "pieces") {
            const GameSession* s = app_.session();
            if (s == nullptr || s->network() == nullptr) {
                return "no game with a transport model is running";
            }
            if (!cx || !cy) {
                return "a pieces query needs \"cell_x\" and \"cell_y\" (the first map cell)";
            }
            std::string text;
            const std::int64_t n =
                count_pieces(s->network()->map, static_cast<int>(*cx), static_cast<int>(*cy), static_cast<int>(w),
                             static_cast<int>(h), level ? static_cast<int>(*level) : -1, &text);
            OA4_LOG_INFO("game_script", "pieces in {}x{} cells from ({}, {}): {}{}", w, h, *cx, *cy, n, text);
            return {};
        }
        if (of != "cell") {
            return std::format("\"of\" is camera, cell, vehicle or pieces, not \"{}\"", of);
        }
        if (!cx || !cy) {
            return "a cell query needs \"cell_x\" and \"cell_y\"";
        }
        Point p;
        bool visible = false;
        if (const std::string e = cell_to_canvas(app_, *cx, *cy, level, view, p, &visible); !e.empty()) {
            return e;
        }
        std::string data;
        if (const GameSession* s = app_.session(); s != nullptr && s->network() != nullptr) {
            const sim::transport::MapLayers& map = s->network()->map;
            const int x = static_cast<int>(*cx);
            const int y = static_cast<int>(*cy);
            data =
                std::format(" water {} height {} ground_level {} ground {} flags {}", cell_is_water(map, x, y),
                            map.max_corner(x, y), map.ground_level(x, y), map.cell_type(x, y), map.height_flags(x, y));
        }
        OA4_LOG_INFO("game_script", "cell ({}, {}) in view {}: canvas pixel ({}, {}) {}{}", *cx, *cy, view, p.x, p.y,
                     visible ? "visible" : "outside the view", data);
        return {};
    }
    if (what == "expect") {
        const GameSession* s = app_.session();
        const auto cash = f.opt_int("cash");
        const std::string change = f.text("cash_change");
        const Json* delta = f.j.find("cash_delta");
        f.used.emplace_back("cash_delta");
        const auto camera_x = f.opt_int("camera_x");
        const auto camera_y = f.opt_int("camera_y");
        const auto zoom = f.opt_int("zoom");
        const auto magnify = f.opt_int("magnify");
        const auto picked = f.opt_int("picked_view");
        const std::int64_t view = f.integer("view", 0);
        const auto cell_x = f.opt_int("cell_x");
        const auto cell_y = f.opt_int("cell_y");
        const auto pixel_x = f.opt_int("pixel_x");
        const auto pixel_y = f.opt_int("pixel_y");
        const auto visible = f.opt_flag("visible");
        const auto water = f.opt_flag("water");
        const auto height = f.opt_int("height");
        const auto ground_level = f.opt_int("ground_level");
        const auto ground = f.opt_int("ground");
        const auto x = f.opt_int("x");
        const auto y = f.opt_int("y");
        const auto level = f.opt_int("level");
        const auto piece = f.opt_int("piece");
        const auto piece_not = f.opt_int("piece_not");
        const auto sprite = f.opt_int("sprite");
        const auto sprite_not = f.opt_int("sprite_not");
        const Json* window = f.get("window", Json::Kind::string, false);
        const std::string rule = f.text("rule");
        const Json* value = f.j.find("value");
        f.used.emplace_back("value");
        const auto speed = f.opt_int("speed");
        const auto views = f.opt_int("views");
        const auto fast = f.opt_flag("fast_forward");
        const auto turbo = f.opt_int("turbo");
        const std::string screen = f.text("screen");
        const auto year = f.opt_int("year");
        const auto month = f.opt_int("month");
        const auto day = f.opt_int("day");
        const auto message = f.opt_flag("message_open");
        const auto vehicle = f.opt_int("vehicle");
        const auto v_model = f.opt_int("model");
        const auto v_on_map = f.opt_flag("on_map");
        const auto v_outside = f.opt_flag("outside");
        const auto v_reversed = f.opt_flag("reversed");
        const auto v_head_x = f.opt_int("head_x");
        const auto v_head_y = f.opt_int("head_y");
        const auto v_head_level = f.opt_int("head_level");
        const auto v_cars = f.opt_int("cars");
        const auto v_load = f.opt_int("load");
        const auto v_countdown = f.opt_int("countdown");
        const auto v_last_x = f.opt_int("last_x");
        const auto v_last_y = f.opt_int("last_y");
        const auto v_state = f.opt_int("vehicle_state");
        const auto v_station = f.opt_int("vehicle_station");
        const Json* v_stops = f.j.find("stops");
        f.used.emplace_back("stops");
        const auto pieces = f.opt_int("pieces");
        const auto pieces_min = f.opt_int("pieces_min");
        const auto area_w = f.integer("w", 1);
        const auto area_h = f.integer("h", 1);
        if (const std::string e = f.finish(); !e.empty()) {
            return e;
        }
        const bool vehicle_check = v_model || v_on_map || v_outside || v_reversed || v_head_x || v_head_y ||
                                   v_head_level || v_cars || v_load || v_countdown || v_last_x || v_last_y || v_state ||
                                   v_station || v_stops != nullptr;
        if (vehicle_check && !vehicle) {
            return "a vehicle check needs \"vehicle\" (the slot 0..61)";
        }
        const bool cell_data = water || height || ground_level || ground;
        const bool needs_game = cash || !change.empty() || delta != nullptr || piece || piece_not || sprite ||
                                sprite_not || cell_data || vehicle || pieces || pieces_min || pixel_x || pixel_y ||
                                visible || !rule.empty() || year || month || day;
        if (needs_game && s == nullptr) {
            return "no game is running";
        }
        if (view < 0 || view >= app_.map_views()) {
            return std::format("view {}: only {} map view(s) are shown", view, app_.map_views());
        }
        if (camera_x || camera_y) {
            const render::MapViewport vp = app_.map_window_viewport(static_cast<int>(view));
            if (camera_x) {
                if (const std::string e = check_int("camera_x", *camera_x, vp.cell_x); !e.empty()) {
                    return e;
                }
            }
            if (camera_y) {
                if (const std::string e = check_int("camera_y", *camera_y, vp.cell_y); !e.empty()) {
                    return e;
                }
            }
        }
        if (zoom) {
            if (const std::string e = check_int("zoom", *zoom, app_.map_zoom()); !e.empty()) {
                return e;
            }
        }
        if (magnify) {
            if (const std::string e = check_int("magnify", *magnify, app_.map_magnify()); !e.empty()) {
                return e;
            }
        }
        if (picked) {
            if (const std::string e = check_int("picked_view", *picked, app_.picked_view()); !e.empty()) {
                return e;
            }
        }
        if (pixel_x || pixel_y || visible) {
            // The cell's canvas pixel in `view`, as click / drag with "cell_x" / "cell_y" would aim at it.
            if (!cell_x || !cell_y) {
                return "a pixel check needs \"cell_x\" and \"cell_y\" (and optional \"level\", \"view\")";
            }
            Point p;
            bool inside = false;
            if (const std::string e = cell_to_canvas(app_, *cell_x, *cell_y, level, view, p, &inside); !e.empty()) {
                return e;
            }
            const std::string where = std::format("cell ({}, {}) in view {}", *cell_x, *cell_y, view);
            if (pixel_x) {
                if (const std::string e = check_int(where + " pixel_x", *pixel_x, p.x); !e.empty()) {
                    return e;
                }
            }
            if (pixel_y) {
                if (const std::string e = check_int(where + " pixel_y", *pixel_y, p.y); !e.empty()) {
                    return e;
                }
            }
            if (visible && *visible != inside) {
                return std::format("expected {} visible {}, it is {} (pixel {}, {})", where, *visible, inside, p.x,
                                   p.y);
            }
        }
        if (delta != nullptr) {
            if (!marked_cash_) {
                return "\"cash_delta\" needs a {\"do\":\"mark\"} step before";
            }
            const std::int64_t change_now = s->state().cash - *marked_cash_;
            std::optional<std::int64_t> lo;
            std::optional<std::int64_t> hi;
            if (delta->kind() == Json::Kind::number) {
                lo = hi = delta->as_int();  // an exact change
            } else if (delta->is_object()) {
                for (const std::string& k : delta->keys()) {
                    if (k != "min" && k != "max") {
                        return std::format("\"cash_delta\": unknown field \"{}\" (min, max)", k);
                    }
                }
                const Json* mn = delta->find("min");
                const Json* mx = delta->find("max");
                if ((mn != nullptr && mn->kind() != Json::Kind::number) ||
                    (mx != nullptr && mx->kind() != Json::Kind::number)) {
                    return "\"cash_delta\": min and max are numbers";
                }
                if (mn != nullptr) {
                    lo = mn->as_int();
                }
                if (mx != nullptr) {
                    hi = mx->as_int();
                }
                if (!lo && !hi) {
                    return "\"cash_delta\" needs \"min\" and/or \"max\"";
                }
            } else {
                return "\"cash_delta\" is a number (exact) or {\"min\":..,\"max\":..}";
            }
            if ((lo && change_now < *lo) || (hi && change_now > *hi)) {
                return std::format("expected a cash change of {}..{}, it was {} ({} -> {})",
                                   lo ? std::to_string(*lo) : "-", hi ? std::to_string(*hi) : "-", change_now,
                                   *marked_cash_, s->state().cash);
            }
        }
        if (cash) {
            if (const std::string e = check_int("cash", *cash, s->state().cash); !e.empty()) {
                return e;
            }
        }
        if (!change.empty()) {
            if (change != "decrease" && change != "increase" && change != "none") {
                return std::format("\"cash_change\" is decrease, increase or none, not \"{}\"", change);
            }
            if (!marked_cash_) {
                return "\"cash_change\" needs a {\"do\":\"mark\"} step before";
            }
            const std::int64_t now = s->state().cash;
            const std::int64_t before = *marked_cash_;
            const char* actual = now < before ? "decrease" : (now > before ? "increase" : "none");
            if (change != actual) {
                return std::format("expected cash to {}, it went {} -> {} ({})", change, before, now, actual);
            }
        }
        if (cell_data) {
            if (!x || !y) {
                return "a cell check needs \"x\" and \"y\"";
            }
            const sim::transport::Network* net = s->network();
            if (net == nullptr) {
                return "the game has no transport model (no executable tables)";
            }
            if (*x < 0 || *y < 0 || *x >= 128 || *y >= 128) {
                return std::format("cell ({}, {}) is outside the map", *x, *y);
            }
            const int cx = static_cast<int>(*x);
            const int cy = static_cast<int>(*y);
            const std::string where = std::format("cell ({}, {})", cx, cy);
            if (water && *water != cell_is_water(net->map, cx, cy)) {
                return std::format("{}: expected water {}, it is {}", where, *water, !*water);
            }
            // Heights in quarter levels (the highest corner); ground_level is the whole level L of the cell.
            if (height) {
                if (const std::string e = check_int(where + " height", *height, net->map.max_corner(cx, cy));
                    !e.empty()) {
                    return e;
                }
            }
            if (ground_level) {
                if (const std::string e =
                        check_int(where + " ground_level", *ground_level, net->map.ground_level(cx, cy));
                    !e.empty()) {
                    return e;
                }
            }
            if (ground) {
                if (const std::string e = check_int(where + " ground", *ground, net->map.cell_type(cx, cy));
                    !e.empty()) {
                    return e;
                }
            }
        }
        if (piece || piece_not || sprite || sprite_not) {
            if (!x || !y || !level) {
                return "a cell check needs \"x\", \"y\" and \"level\"";
            }
            const sim::transport::Network* net = s->network();
            if (net == nullptr) {
                return "the game has no transport model (no executable tables)";
            }
            if (*x < 0 || *y < 0 || *x >= 128 || *y >= 128) {
                return std::format("cell ({}, {}) is outside the map", *x, *y);
            }
            const int cx = static_cast<int>(*x);
            const int cy = static_cast<int>(*y);
            const int lv = static_cast<int>(*level);
            const std::int64_t have_piece = net->map.track_sprite(cx, cy, lv);
            const std::int64_t have_sprite = net->map.cell_sprite(cx, cy, lv);
            const std::string where = std::format("cell ({}, {}) level {}", cx, cy, lv);
            if (piece && have_piece != *piece) {
                return std::format("{}: expected piece {}, it is {}", where, *piece, have_piece);
            }
            if (piece_not && have_piece == *piece_not) {
                return std::format("{}: the piece is {}, which was not expected", where, have_piece);
            }
            if (sprite && have_sprite != *sprite) {
                return std::format("{}: expected sprite {}, it is {}", where, *sprite, have_sprite);
            }
            if (sprite_not && have_sprite == *sprite_not) {
                return std::format("{}: the sprite is {}, which was not expected", where, have_sprite);
            }
        }
        if (vehicle) {
            const sim::transport::Network* net = s->network();
            if (net == nullptr) {
                return "the game has no transport model (no executable tables)";
            }
            if (*vehicle < 0 || *vehicle >= static_cast<std::int64_t>(sim::transport::kAllSlots)) {
                return std::format("vehicle slot {} is outside 0..61", *vehicle);
            }
            namespace tr = sim::transport;
            const tr::Vehicle& v = net->vehicles[static_cast<std::size_t>(*vehicle)];
            const std::string label = std::format("vehicle {}", *vehicle);
            const std::string at = vehicle_text(*net, s->state(), static_cast<unsigned>(*vehicle));
            const auto fail_with = [&](const std::string& e) { return std::format("{} [{}]", e, at); };
            const auto num = [&](std::string_view name, const std::optional<std::int64_t>& want, std::int64_t have) {
                return want ? check_int(std::format("{} {}", label, name), *want, have) : std::string{};
            };
            const auto flag = [&](std::string_view name, const std::optional<bool>& want, bool have) {
                return want && *want != have ? std::format("expected {} {} {}, it is {}", label, name, *want, have)
                                             : std::string{};
            };
            const tr::Car& head = v.cars[0];
            for (const std::string& e :
                 {num("model", v_model, v.model), flag("on_map", v_on_map, v.on_map()),
                  flag("outside", v_outside, (v.flags & tr::kFlagOutside) != 0),
                  flag("reversed", v_reversed, (v.flags & tr::kFlagReversed) != 0), num("head_x", v_head_x, head.x),
                  num("head_y", v_head_y, head.y), num("head_level", v_head_level, head.level & 0x0F),
                  num("cars", v_cars, v.cars_n), num("load", v_load, v.load),
                  num("countdown", v_countdown, v.countdown), num("last_x", v_last_x, v.last_x),
                  num("last_y", v_last_y, v.last_y), num("state", v_state, v.state),
                  num("station", v_station, v.station)}) {
                if (!e.empty()) {
                    return fail_with(e);
                }
            }
            if (v_stops != nullptr) {
                if (v_stops->kind() != Json::Kind::array) {
                    return "\"stops\" is an array of station numbers";
                }
                std::vector<int> want;
                for (const Json& e : v_stops->items()) {
                    want.push_back(static_cast<int>(e.as_int()));
                }
                if (want != vehicle_stops(*net, s->state(), static_cast<unsigned>(*vehicle))) {
                    return fail_with(std::format("{}: the schedule's stops differ", label));
                }
            }
        }
        if (pieces || pieces_min) {
            if (!x || !y) {
                return "a pieces check needs \"x\" and \"y\" (the first map cell; \"w\", \"h\" size the area)";
            }
            const sim::transport::Network* net = s->network();
            if (net == nullptr) {
                return "the game has no transport model (no executable tables)";
            }
            if (area_w < 1 || area_h < 1 || area_w > 128 || area_h > 128) {
                return "\"w\" and \"h\" must be 1..128";
            }
            std::string list;
            const std::int64_t have =
                count_pieces(net->map, static_cast<int>(*x), static_cast<int>(*y), static_cast<int>(area_w),
                             static_cast<int>(area_h), level ? static_cast<int>(*level) : -1, &list);
            const std::string where = std::format("pieces in {}x{} cells from ({}, {})", area_w, area_h, *x, *y);
            if (pieces && have != *pieces) {
                return std::format("expected {} {}, there are {}:{}", where, *pieces, have, list);
            }
            if (pieces_min && have < *pieces_min) {
                return std::format("expected at least {} {}, there are {}:{}", *pieces_min, where, have, list);
            }
        }
        if (window != nullptr && app_.window_name() != window->as_string()) {
            return std::format("expected window \"{}\", the open window is \"{}\"", window->as_string(),
                               app_.window_name());
        }
        if (!rule.empty()) {
            const sim::OptionInfo* info = sim::find_option(rule);
            if (info == nullptr) {
                return std::format("unknown rule \"{}\"", rule);
            }
            if (value == nullptr) {
                return "a rule check needs \"value\"";
            }
            const std::int64_t have = info->is_switch() ? (sim::option_flag(s->rules(), *info) ? 1 : 0)
                                                        : sim::option_number(s->rules(), *info);
            const std::int64_t want =
                value->kind() == Json::Kind::boolean ? (value->as_bool() ? 1 : 0) : value->as_int();
            if (have != want) {
                return std::format("expected rule {} = {}, it is {}", rule, want, have);
            }
        }
        if (speed) {
            if (const std::string e = check_int("speed", *speed, app_.settings().speed); !e.empty()) {
                return e;
            }
        }
        if (views) {
            if (const std::string e = check_int("views", *views, app_.map_views()); !e.empty()) {
                return e;
            }
        }
        if (fast && *fast != app_.fast_forward()) {
            return std::format("expected fast_forward {}, it is {}", *fast, app_.fast_forward());
        }
        if (turbo) {
            if (const std::string e = check_int("turbo", *turbo, app_.turbo_step()); !e.empty()) {
                return e;
            }
        }
        if (!screen.empty()) {
            if (screen != "title" && screen != "map") {
                return "\"screen\" is title or map";
            }
            if ((screen == "title") != app_.on_title_screen()) {
                return std::format("expected the {} screen, it is the {} screen", screen,
                                   app_.on_title_screen() ? "title" : "map");
            }
        }
        if (year) {
            if (const std::string e = check_int("year", *year, s->state().year); !e.empty()) {
                return e;
            }
        }
        if (month) {
            if (const std::string e = check_int("month", *month, s->state().month); !e.empty()) {
                return e;
            }
        }
        if (day) {
            if (const std::string e = check_int("day", *day, s->state().day); !e.empty()) {
                return e;
            }
        }
        if (message && *message != app_.message_open()) {
            return std::format("expected message_open {}, it is {}", *message, app_.message_open());
        }
        return {};
    }
    return std::format(
        "unknown step \"{}\" (key, click, drag, move, click_cell, drag_cells, move_cell, wheel, frames, wait_days, "
        "speed, press, open_window, shot, save, load, mark, query, expect)",
        what);
}

}  // namespace oa4::app
