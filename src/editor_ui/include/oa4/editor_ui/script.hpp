#pragma once
// Editor scripts (#242, `openA4 --editor --editor-script <file>`): drive the map editor without a mouse, for tests,
// play-tests and screenshot series. A script is JSON lines like the editor's journal: one object per line, blank
// lines and lines starting with '#' are skipped. A line with "cmd" is an editor command in the journal's format
// (docs/building.md, editor::from_json) and runs as one undo step; a line with "do" is a script step:
//
//   {"do":"tool","name":"ground"}                 select, height, ground, building, town, rail, road, station,
//                                                 demolish, vehicle, super_project, scenario
//   {"do":"brush","size":3}   {"do":"level","level":5}  (null = ground level)   {"do":"mode","expert":true}
//   {"do":"lang","lang":"en"}   {"do":"scale","percent":150}  (0 = auto; the UI scale, i.e. the DPI of the panels)
//   {"do":"pick","list":"ground","index":2}       choice lists: ground, stage, building (+"group"), town, station,
//                                                 stop, slope, piece, project, direction; index counts the tiles
//   {"do":"click","x":10,"y":12,"remove":false}   the current tool at a map cell (the mouse click's effect)
//   {"do":"drag","x":10,"y":12,"x2":14,"y2":12}   a drag from cell to cell (one undo step)
//   {"do":"undo"}  {"do":"redo"}  {"do":"panel","name":"history"}
//   {"do":"frames","n":3}                         let n frames run (the UI settles, headless frames are fixed 1/60 s)
//   {"do":"shot","file":"a.png"}                  the map picture after the frame that follows the steps so far
//                                                 (no "frames" step needed before a final shot); "window":true = the
//                                                 whole window with the panels (needs a window; --window sets the
//                                                 aspect)
//   {"do":"expect","tool":"ground","brush":3,"dirty":true,"status":"text"}   fails the script when one differs
//   {"do":"save_as","folder":"out"}
//
// Refused clicks fail the step ("allow_refusal":true keeps going). The first failing step ends the script with its
// line number, the step and the reason.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"

namespace oa4::editor_ui {

class EditorShell;

struct ScriptStep {
    std::size_t line = 0;  // 1-based line in the file
    save::Json json{};
};

struct Script {
    std::vector<ScriptStep> steps{};
};

// Parses every line up front; nullopt with `error` ("line 7: ...") for the first bad one.
[[nodiscard]] std::optional<Script> parse_script(std::string_view text, std::string& error);

// What the steps need from the loop that runs the frames.
class ScriptHost {
public:
    ScriptHost() = default;
    ScriptHost(const ScriptHost&) = delete;
    ScriptHost& operator=(const ScriptHost&) = delete;
    ScriptHost(ScriptHost&&) = delete;
    ScriptHost& operator=(ScriptHost&&) = delete;
    virtual ~ScriptHost() = default;
    virtual void wait_frames(std::uint64_t n) = 0;
    // The screenshot is taken after the next frame; false when the host cannot (no window).
    virtual bool shot(const std::filesystem::path& file, bool window) = 0;
};

// Runs one step; returns an empty string, or the reason it failed.
[[nodiscard]] std::string run_script_step(EditorShell& shell, ScriptHost& host, const ScriptStep& step);

}  // namespace oa4::editor_ui
