// Super Projects in the map editor (super_project_commands.hpp; design docs/design/super-project.md 3).
#include <format>
#include <string>
#include <utility>

#include "oa4/core/log.hpp"
#include "super_project_detail.hpp"

namespace oa4::editor {
namespace {

namespace tr = sim::transport;

Result refuse(Refusal r, std::string message) {
    OA4_LOG_WARN("editor.cmd", "{}", message);
    Result out;
    out.refusal = r;
    out.message = std::move(message);
    return out;
}

bool is_line_piece(std::uint8_t t) noexcept {
    return t == 0x41 || t == 0x43 || t == 0x45 || t == 0x47 || t == 0x1C || t == 0x08;
}
bool is_guideway(std::uint8_t t) noexcept {
    return t >= 0x64 && t <= 0x67;
}
bool is_support(std::uint8_t t) noexcept {
    return t == 0x37 || t == 0x0F;
}

void clear_cell(tr::Network& net, int x, int y, int level, bool supports) {
    if (!tr::MapLayers::inside(x, y)) {
        return;
    }
    if (is_line_piece(net.map.track_sprite(x, y, level + 1))) {
        (void)net.map.set_track_sprite(x, y, level + 1, tr::kNoSprite);
    }
    if (is_guideway(net.map.track_sprite(x, y, level))) {
        (void)net.map.set_track_sprite(x, y, level, tr::kNoSprite);
    }
    if (!supports) {
        return;
    }
    for (int l = 0; l < level; ++l) {  // only a pure support column (supports are never written over other track)
        const std::uint8_t t = net.map.track_sprite(x, y, l);
        if (t != tr::kNoSprite && !is_support(t)) {
            return;
        }
    }
    for (int l = 0; l < level; ++l) {
        if (is_support(net.map.track_sprite(x, y, l))) {
            (void)net.map.set_track_sprite(x, y, l, tr::kNoSprite);
        }
    }
}

}  // namespace

bool allowed_project_start(std::int32_t flag, std::int32_t x, std::int32_t y) noexcept {
    return (flag == 0 || flag == 1) && tr::valid_pick_point(flag, x, y - tr::kReducedMapFirstRow);
}

tr::ReplayResult project_line_cells(const tr::Network& net, std::int32_t project, std::int32_t flag, std::int32_t x,
                                    std::int32_t y) {
    if (!allowed_project_start(flag, x, y) || (project != 0 && project != 1)) {
        return {};
    }
    const int level = tr::project_level(net, flag, x, y);
    if (level < 0) {
        return {};
    }
    tr::Network copy = net;
    sim::SuperProject r;
    r.flag = static_cast<std::int16_t>(flag);
    r.px = static_cast<std::int16_t>(x);
    r.py = static_cast<std::int16_t>(y - tr::kReducedMapFirstRow);
    r.level = static_cast<std::int16_t>(level);
    return tr::project_replay(copy, r, project, -1);
}

namespace detail {

Result run_super_project(const SetSuperProject& e, tr::Network& net, sim::GameState& state) {
    if ((e.project != 0 && e.project != 1) || !allowed_project_start(e.flag, e.x, e.y) || e.state < 0 || e.state > 2 ||
        e.cells < 0 || e.cells > 2 * tr::kMapSize) {
        return refuse(
            Refusal::invalid_argument,
            std::format("set_super_project project {} flag {} start ({}, {}) state {} cells {}: project 0..1, "
                        "flag 0..1, start on row 6 or column {} (rows 7..126), state 0..2, cells 0..256",
                        e.project, e.flag, e.x, e.y, e.state, e.cells, e.flag == 0 ? 127 : 0));
    }
    const auto p = static_cast<std::size_t>(e.project);
    if (state.super_projects[p].state != 0) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_super_project {}: the project is in state {}; clear it first", e.project,
                                  state.super_projects[p].state));
    }
    sim::SuperProject r = state.super_projects[p];
    r.flag = static_cast<std::int16_t>(e.flag);
    r.px = static_cast<std::int16_t>(e.x);
    r.py = static_cast<std::int16_t>(e.y - tr::kReducedMapFirstRow);
    r.hx = static_cast<std::int16_t>(e.x);
    r.hy = static_cast<std::int16_t>(e.y);
    const int level = tr::project_level(net, e.flag, e.x, e.y);
    r.level = static_cast<std::int16_t>(level);
    if (level > 0) {
        r.lines = tr::project_cost(e.project, tr::project_survey(net, e.flag, r.px, r.py)).lines;
    }
    if (e.state == 0) {
        state.super_projects[p] = r;
        OA4_LOG_DEBUG("editor.cmd", "set_super_project {}: state 0, P ({}, {}) flag {} L {}", e.project, r.px, r.py,
                      r.flag, r.level);
        return {};
    }
    if (level < 0) {
        return refuse(Refusal::sim_refused,
                      std::format("set_super_project {} start ({}, {}) flag {}: the site is unsuitable (no free level "
                                  "3 / 4 along the line, message 0x39)",
                                  e.project, e.x, e.y, e.flag));
    }
    const sim::SuperProject& other = state.super_projects[1 - p];
    if (other.flag == r.flag && other.px == r.px && other.py == r.py) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_super_project {}: the other project has the same direction and start (the "
                                  "original's ACCEPT refuses that)",
                                  e.project));
    }
    if (e.state == 2 && net.vehicles[tr::kProjectSlot[p]].model != 0) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_super_project {}: slot {} is not empty", e.project, tr::kProjectSlot[p]));
    }
    tr::Network copy = net;
    const tr::ReplayResult rep = tr::project_replay(copy, r, e.project, e.state == 1 ? e.cells : -1);
    if (e.state == 2) {
        if (!rep.edge) {
            return refuse(Refusal::sim_refused,
                          std::format("set_super_project {}: the line is blocked at ({}, {}) after {} cells; it cannot "
                                      "be finished on this map",
                                      e.project, r.hx, r.hy, rep.built));
        }
        r.state = 2;
        tr::project_complete(copy, e.project, r);
    } else {
        r.state = 1;
    }
    net = std::move(copy);
    state.super_projects[p] = r;
    OA4_LOG_DEBUG("editor.cmd", "set_super_project {}: state {}, S ({}, {}) flag {} L {}, {} cells built{}", e.project,
                  r.state, e.x, e.y, r.flag, r.level, rep.built, rep.blocked ? ", waits at a blocked cell" : "");
    return {};
}

Result run_super_project(const ClearSuperProject& e, tr::Network& net, sim::GameState& state) {
    if (e.project != 0 && e.project != 1) {
        return refuse(Refusal::invalid_argument, std::format("clear_super_project {}: project 0..1", e.project));
    }
    const auto p = static_cast<std::size_t>(e.project);
    sim::SuperProject& r = state.super_projects[p];
    if (r.state != 0 && r.level > 0) {
        const int d = tr::project_dir(r.flag);
        const tr::Cell s = tr::start_of(r.px, r.py);
        const tr::Cell behind = tr::neighbour(net.tables, s.x, s.y, (d + 4) & 7);
        clear_cell(net, behind.x, behind.y, r.level, false);
        tr::Cell c = s;
        for (int k = 0; k <= 2 * tr::kMapSize && tr::MapLayers::inside(c.x, c.y); ++k) {
            clear_cell(net, c.x, c.y, r.level, k > 0);
            if (c.x == r.hx && c.y == r.hy) {
                break;
            }
            c = tr::neighbour(net.tables, c.x, c.y, d);
        }
    }
    if (r.state == 2) {
        net.vehicles[tr::kProjectSlot[p]] = tr::Vehicle{};
    }
    r.state = 0;
    r.level = -1;
    r.hx = static_cast<std::int16_t>(r.px);
    r.hy = static_cast<std::int16_t>(r.py + tr::kReducedMapFirstRow);
    OA4_LOG_DEBUG("editor.cmd", "clear_super_project {}", e.project);
    return {};
}

}  // namespace detail

}  // namespace oa4::editor
