#pragma once
// Super Projects in the map editor (E10 b; docs/design/super-project.md 3, docs/spec/super-projects.md 9). The editor
// writes a project the original loads and continues: the start is one of the 248 edge positions per direction (P =
// start - 6 rows), the level comes from the original's rule on the current map, and the line is built by replaying
// the game's own build step (sim/transport/super_project.hpp) in free mode, so the pieces, the extra track piece
// behind the start, the construction marker and the supports are exactly the game's. Nothing is booked.

#include <cstdint>
#include <string_view>

#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::editor {

// Sets project `project` (0 HGV, 1 Schwebebahn), which must be in state 0 (clear_super_project first):
//   state 0: only the words (flag, P, H = S, L by the level rule or -1, cost lines from the survey when L is valid);
//   state 1: L must be valid; the build step is replayed `cells` times from H = S (a blocked cell ends the replay, the
//            project then waits there like in the game);
//   state 2: replay to the edge, then the completion (portals, train in slot 50 / 51, which must be empty).
// Refused (nothing changes) for a start the dialog cannot produce, no valid level (state >= 1), the other project
// with the same direction and P (state >= 1; the original's ACCEPT refuses that), or a state-2 replay that blocks.
struct SetSuperProject {
    static constexpr std::string_view kName = "set_super_project";
    std::int32_t project = 0;
    std::int32_t flag = 1;  // 0: d = 3 (start on row 6 or column 127), 1: d = 5 (row 6 or column 0)
    std::int32_t x = 0;     // start cell S = (x, y): (0..127, 6), or (127 / 0, 7..126)
    std::int32_t y = 6;
    std::int32_t state = 0;  // 0, 1, 2
    std::int32_t cells = 0;  // state 1: build steps to replay
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("project", s.project);
        f("flag", s.flag);
        f("x", s.x);
        f("y", s.y);
        f("state", s.state);
        f("cells", s.cells);
    }
};

// Removes project `project`: the project pieces on its line (the track piece behind the start, track / tunnel pieces,
// marker and portals on L + 1, the guideway on L), the supports under line cells that hold nothing else below L, and
// the train of slot 50 / 51; then state 0, L = -1 (flag, P and the cost lines stay, like a map's stale words).
struct ClearSuperProject {
    static constexpr std::string_view kName = "clear_super_project";
    std::int32_t project = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("project", s.project);
    }
};

// The start cell S <-> the dialog's pick point P (P = S - 6 rows) and whether S is an allowed start for `flag`.
[[nodiscard]] bool allowed_project_start(std::int32_t flag, std::int32_t x, std::int32_t y) noexcept;
// Cells the line from S would get by the replay on the current map (the stage slider's range), on a copy.
[[nodiscard]] sim::transport::ReplayResult project_line_cells(const sim::transport::Network& net, std::int32_t project,
                                                              std::int32_t flag, std::int32_t x, std::int32_t y);

}  // namespace oa4::editor
