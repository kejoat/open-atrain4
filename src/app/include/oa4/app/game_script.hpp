#pragma once
// `openA4 --headless --game-script <file>` (#252): a script drives the game through the same input path the SDL events
// take (game_input.hpp, the #183 pointer seam), so scripted play-tests exercise the real key, mouse and wheel
// handling. Deterministic: headless frames advance the game by a fixed step, and a script only acts between frames.
// The first failing step names file:line (the runner's error()) and the run exits with 1.
//
// Format: one JSON object per line, "do" names the step; empty lines and lines starting with '#' are skipped (the map
// editor's --editor-script has the same shape). Positions are canvas pixels ("x", "y": what --shot shows), or a map
// cell ("cell_x", "cell_y", optional "level" = the working plane, "view" 0..2 = the split view).
//   {"do":"key","name":"e","mods":["ctrl"],"action":"tap"}   tap (default) | down | up; names: a-z 0-9 f1-f12 enter
//                                          escape space tab backspace delete insert home end pageup pagedown up down
//                                          left right plus minus equals ctrl shift alt
//   {"do":"click","x":625,"y":411,"button":"left","mods":["shift"]}        left (default) | right | middle
//   {"do":"drag","cell_x":40,"cell_y":40,"to_cell_x":44,"to_cell_y":40,"steps":4}   (to_x / to_y for pixels)
//   {"do":"move","x":10,"y":10}  {"do":"wheel","dy":1,"x":300,"y":200,"mods":["ctrl"]}
//   {"do":"frames","n":30}  {"do":"wait_days","n":2}  {"do":"speed","value":80}
//   {"do":"open_window","name":"tool_rail"}  {"do":"press","code":160}  (GameApp::press, a button's event code)
//   {"do":"shot","file":"a.png","window":false}  {"do":"save","slot":1}  {"do":"load","slot":1}
//   {"do":"click_cell","cell_x":40,"cell_y":40,"view":1}  {"do":"drag_cells",...}  {"do":"move_cell",...}: click, drag
//       and move that must name map cells (never pixels); "view" is the split view whose camera is used. A drag's
//       end cell ("to_cell_x") may lie outside the view (e.g. the hidden edge band) as long as its pixel is inside the
//       canvas; the start, click and move cells must be in the view.
//   Game time stays paused while a tool window is open (the clock only runs on the bare map): press Esc (or close the
//   window) before "wait_days" / "frames" that should let time pass.
//   {"do":"mark"}  remembers the cash for expect's "cash_change" / "cash_delta"
//   {"do":"query","of":"camera","view":0}  logs (game_script, INFO) the camera cell and offset, zoom, magnify, views
//   {"do":"query","of":"cell","cell_x":40,"cell_y":40,"view":0,"level":3}  logs the cell's canvas pixel, whether it is
//       inside the view, and (with a game) water, height (quarter levels), ground_level, ground (cell type), flags
//   {"do":"query","of":"vehicle","slot":0}  logs the vehicle's record (flags, head cell, load, last stop, schedule
//   stops)
//   {"do":"query","of":"pieces","cell_x":40,"cell_y":40,"w":3,"h":3,"level":4}  logs every track piece (levels 0..11,
//       "level" = only that one) in the w x h cells from the first one: where a ramp, bridge or portal piece sits
//   {"do":"expect", ...}  every given check must hold: "cash", "cash_change" (decrease | increase | none), "cash_delta"
//       (a number = exactly that change since mark, or {"min":..,"max":..}), "camera_x" / "camera_y" / "zoom" (1 full,
//       2 half) / "magnify" / "picked_view" (+ "view" = which map window, default 0), "cell_x","cell_y" with
//       "pixel_x" / "pixel_y" / "visible" (+ "level", "view"), "x","y" with "water", "height", "ground_level",
//       "ground"; "x","y","level" with "piece" / "piece_not" (track sprite) and "sprite" / "sprite_not" (cell sprite),
//       "window"
//       "x","y" with "w","h" (default 1) and "level" with "pieces" (exact count) / "pieces_min" of track pieces in the
//       area; "vehicle" (slot 0..51) with "model", "on_map", "outside" (waiting outside the map), "reversed",
//       "head_x", "head_y", "head_level", "cars", "load", "countdown", "last_x", "last_y", "vehicle_state",
//       "vehicle_station" and "stops" (the schedule's station numbers in order); a failure prints the whole record;
//       "window" (name of the open window, "" = none), "rule" + "value", "speed", "views", "fast_forward", "turbo",
//       "screen" (title | map), "year", "month", "day", "message_open"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/pointer_input.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/save/json.hpp"

namespace oa4::app {

class GameApp;

struct GameScriptStep {
    std::size_t line = 0;
    save::Json json;
};

struct GameScript {
    std::string name;  // the file name in error messages
    std::vector<GameScriptStep> steps;
};

// nullopt and `error` ("line N: what") for text that is no script.
[[nodiscard]] std::optional<GameScript> parse_game_script(std::string_view text, std::string name, std::string& error);

// What the runner needs from the program around the game: the event path, the canvas mapping and pictures.
class GameScriptHost {
public:
    virtual ~GameScriptHost() = default;
    // The event as if the platform had delivered it (openA4: the handler of poll_event's events).
    virtual void inject(const platform::Event& event) = 0;
    // Where the canvas is in the window this frame.
    [[nodiscard]] virtual PointerMapping mapping() = 0;
    // Writes the last frame (the canvas, or with `window` the whole window); the error text, empty when it worked.
    [[nodiscard]] virtual std::string shot(const std::filesystem::path& file, bool window) = 0;
};

class GameScriptRunner {
public:
    enum class State : std::uint8_t { running, done, failed };

    GameScriptRunner(GameScript script, GameApp& app, GameScriptHost& host);

    // Once per frame before the game's frame: runs the steps until one has to wait for frames.
    State pump();
    // Once per frame after it: counts the waits down.
    void frame_done();

    [[nodiscard]] State state() const noexcept { return state_; }
    // "<script>:<line>: what" once failed.
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    struct Action {
        std::optional<platform::Event> event;
        std::uint32_t frames = 0;  // frames to wait after the event
    };
    // A step's result: the error text, empty when it worked.
    std::string run_step(const GameScriptStep& step);
    void fail(const GameScriptStep& step, const std::string& what);

    GameScript script_;
    GameApp& app_;
    GameScriptHost& host_;
    std::size_t next_ = 0;
    std::deque<Action> actions_;
    std::uint32_t wait_frames_ = 0;
    std::uint32_t days_left_ = 0;
    std::uint64_t days_frames_ = 0;
    std::uint32_t last_date_ = 0;
    std::optional<std::int64_t> marked_cash_;
    State state_ = State::running;
    std::string error_;
};

}  // namespace oa4::app
