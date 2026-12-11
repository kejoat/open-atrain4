#include "oa4/mapgen/scenario.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"

namespace oa4::mapgen {

namespace {

constexpr int kViewColumns = 14;  // 448 / 32
constexpr int kViewRows = 54;     // 432 / 8

// The land cell nearest to the middle of the used area (rings around it); open water never qualifies.
std::pair<int, int> land_near_middle(const editor::Document& doc, const Box& box) {
    const int mx = (box.x0 + box.x1) / 2;
    const int my = (box.y0 + box.y1) / 2;
    for (int r = 0; r < kGridSize; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) {
                    continue;  // ring r only
                }
                const int x = mx + dx;
                const int y = my + dy;
                if (x < 0 || y < 0 || x >= kGridSize || y >= kGridSize) {
                    continue;
                }
                const editor::CellKind k = editor::describe_cell(doc.map(), x, y).kind;
                if (k != editor::CellKind::water && k != editor::CellKind::empty) {
                    return {x, y};
                }
            }
        }
    }
    return {mx, my};  // a map without any land: nothing better exists
}

}  // namespace

editor::ScenarioOptions scenario_options(Difficulty d) {
    editor::ScenarioOptions o;
    switch (d) {
        case Difficulty::easy:
            o.start_cash = 20'000'000;
            break;
        case Difficulty::normal:
            o.start_cash = 12'500'000;
            break;
        case Difficulty::hard:
            o.start_cash = 7'500'000;
            break;
    }
    o.start_date = std::array<unsigned, 3>{1, 4, 1};
    return o;
}

CameraCell camera_centred_on(int cx, int cy) noexcept {
    CameraCell c;
    c.x = std::clamp(cx - kViewColumns / 2, 1, 111);
    c.y = std::clamp(cy - kViewRows / 2, 0, 60) & ~1;
    return c;
}

ScenarioReport apply_scenario(editor::Document& doc, const Params& params, const std::vector<TownSite>& towns) {
    OA4_LOG_SCOPE("mapgen::apply_scenario", "towns={} difficulty={}", towns.size(), to_string(params.difficulty));
    ScenarioReport report;
    std::pair<int, int> second;
    if (!towns.empty()) {
        report.on_town = true;
        report.focus_x = towns[0].x;
        report.focus_y = towns[0].y;
        const TownSite& t = towns.size() > 1 ? towns[1] : towns[0];
        second = {t.x, t.y};
    } else {
        std::tie(report.focus_x, report.focus_y) = land_near_middle(doc, extent_box(params.extent));
        second = {report.focus_x, report.focus_y};
        OA4_LOG_INFO("mapgen", "scenario: no towns, camera on land near the middle ({}, {})", report.focus_x,
                     report.focus_y);
    }

    doc.begin_bulk("generate scenario");
    const std::array<std::pair<int, int>, 2> looks{std::pair{report.focus_x, report.focus_y}, second};
    for (std::size_t w = 0; w < looks.size(); ++w) {
        const CameraCell c = camera_centred_on(looks[w].first, looks[w].second);
        const editor::Result r = doc.execute(
            editor::SetStartCamera{.window = static_cast<std::int32_t>(w), .x = c.x, .y = c.y, .zoom = 1, .level = 15});
        if (!r.ok()) {
            OA4_LOG_ERROR("mapgen", "scenario: camera window {} at ({}, {}) refused: {}", w, c.x, c.y, r.message);
            doc.rollback();
            throw MapgenError(std::format("generator bug: scenario camera ({}, {}): {}", c.x, c.y, r.message));
        }
    }
    doc.commit();

    // Remake-only start cash and date (the map info is not part of the undo history).
    const editor::ScenarioOptions options = scenario_options(params.difficulty);
    if (const auto bad = editor::check_scenario_options(options)) {
        throw MapgenError("generator bug: scenario options: " + *bad);
    }
    doc.set_map_info(
        editor::scenario_options_to_json(doc.map_info().is_object() ? doc.map_info() : save::Json::object(), options));
    OA4_LOG_DEBUG("mapgen", "scenario: camera on ({}, {}) {}, start cash {} units", report.focus_x, report.focus_y,
                  report.on_town ? "town" : "land", *options.start_cash);
    return report;
}

std::optional<Params> params_from_map_info(const save::Json& map_info) {
    if (!map_info.is_object()) {
        return std::nullopt;
    }
    const save::Json* generator = map_info.find("generator");
    const save::Json* stored = generator != nullptr ? generator->find("parameters") : nullptr;
    if (stored == nullptr) {
        return std::nullopt;
    }
    ParseResult parsed = from_json(*stored);
    if (!parsed.ok()) {
        OA4_LOG_WARN("mapgen", "stored generator parameters do not parse: {}", parsed.errors.front());
        return std::nullopt;
    }
    return parsed.params;
}

}  // namespace oa4::mapgen
