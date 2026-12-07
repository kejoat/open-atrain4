// Tracks, roads and stations in the map editor (roadmap M9.7): the editor tools send the game's own construction
// commands (shared code), so a tool on the same input gives the same layers as the game's tool with money; the
// editor-only commands (portals, raw pieces, junction records, names); the validator rules of map-editor.md 4.5-4.7
// after random tool sequences in both strictness tiers. Synthetic tables (tests/sim/build_test_util.hpp).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor/validator.hpp"

using namespace oa4::editor;
namespace sc = oa4::sim::cmd;
namespace tr = oa4::sim::transport;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

std::unique_ptr<Document> blank() {
    return Document::create_blank(test_tables(), 1, "TRACKS");
}

MapCell step(const Document& doc, MapCell c, int d, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(doc.network().tables, c.x, c.y, d);
        c = {p.x, p.y};
    }
    return c;
}

// The bytes a construction tool can change: map layers and the AS / SB / AP / PB records.
std::vector<std::uint8_t> layers(const tr::Network& net) {
    std::vector<std::uint8_t> out;
    const auto add = [&out](const auto& v) {
        for (const auto x : v) {
            const auto u = static_cast<std::uint32_t>(x);
            out.push_back(static_cast<std::uint8_t>(u & 0xFFU));
            out.push_back(static_cast<std::uint8_t>(u >> 8U));
        }
    };
    add(net.map.mb);
    add(net.map.mr);
    add(net.map.mh);
    add(net.map.ma);
    add(net.map.db);
    add(net.map.dr);
    add(net.map.dc);
    add(net.stations.raw());
    add(net.bus_stops.raw());
    add(net.ap);
    add(net.pb);
    return out;
}

// The game's tool: the same command with money (not free) on a copy of the document's model.
struct GameRun {
    tr::Network net;
    oa4::sim::city::City city;
    oa4::sim::GameState state;
    oa4::sim::RuleOptions rules;
    explicit GameRun(const Document& doc) : net(doc.network()), city(doc.city()), state(doc.av().state) {
        city.net = &net;
        city.rng = nullptr;
        state.cash = 1'000'000'000;
        state.hour = 10;
        state.office_hours = 0;
        state.day_type = 0;
    }
    GameRun(const GameRun&) = delete;
    GameRun& operator=(const GameRun&) = delete;
    GameRun(GameRun&&) = delete;
    GameRun& operator=(GameRun&&) = delete;
    ~GameRun() = default;
    sc::Result apply(const sc::Command& c) {
        return sc::apply(c, {.state = &state, .rules = &rules, .net = &net, .city = &city, .controls = nullptr}, false);
    }
};

// Runs `c` through the editor (free) and through the game's path (with money) and compares the layers.
void same_as_game(Document& doc, const sc::Command& c, std::optional<bool> expect_ok = true) {
    INFO(sc::to_string(c));
    GameRun game(doc);
    const sc::Result g = game.apply(c);
    const Result e = doc.execute(SimCommand{c});
    CHECK(g.ok() == e.sim.ok());
    if (expect_ok) {
        CHECK(e.ok() == *expect_ok);
    }
    CHECK(layers(game.net) == layers(doc.network()));
}

// xorshift32 for the random tool sequences.
struct Rand {
    std::uint32_t x;
    std::uint32_t next() {
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        return x;
    }
    std::int32_t in(std::int32_t lo, std::int32_t hi) {
        return lo + static_cast<std::int32_t>(next() % static_cast<std::uint32_t>(hi - lo + 1));
    }
};

std::size_t count(const std::vector<Finding>& v, std::string_view id) {
    return static_cast<std::size_t>(std::ranges::count(v, id, &Finding::rule));
}

}  // namespace

TEST_CASE("transport tools: drag lines from map cells", "[editor][transport]") {
    const auto doc = blank();
    const auto& tables = doc->network().tables;
    const MapCell s{40, 40};
    for (int d = 0; d < 8; ++d) {
        const MapCell e = step(*doc, s, d, 4);
        const DragLine l = drag_line(tables, s, e, false);
        CHECK(l.dir == d);
        CHECK(l.steps == 4);
        CHECK(l.end == e);
    }
    CHECK(drag_line(tables, s, s, false).dir == -1);
    // Axis-only tools snap a diagonal target to the nearest axis direction.
    CHECK(drag_line(tables, s, step(*doc, s, 2, 3), true).dir % 2 == 1);
    // The command carries the screen row of the start at the level (map row = screen row + 2L).
    const sc::TrackDrag c = track_drag_command(tables, tr::TrackTool::road, false, s, step(*doc, s, 5, 3), 4);
    CHECK(c.x == 40);
    CHECK(c.ys == 40 - 8);
    CHECK(c.view_level == 4);
    CHECK(c.dir == 5);
    CHECK(c.steps == 3);
}

TEST_CASE("transport tools: every tool gives the game tool's layers on the same input", "[editor][transport]") {
    auto doc = blank();
    const MapCell cursor{40, 40};
    const MapCell row = step(*doc, cursor, 7);  // station type 1: track row at cursor + c (7), along a (5)
    const auto& tables = doc->network().tables;

    // Rail along the future track row, a branch (switch + AP record), a road crossing (level crossing).
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::rail, false, row, step(*doc, row, 5, 6), 3));
    CHECK(doc->map().track_sprite(row.x, row.y, 3) == 0x41);
    const MapCell branch = step(*doc, row, 5, 6);
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::rail, false, branch, step(*doc, branch, 0, 1), 3));
    const MapCell road = step(*doc, cursor, 5, 12);
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::road, false, road, step(*doc, road, 3, 6), 3));
    // Monorail, bridges and tunnels (the game's start checks decide; same result in both), a slope at the end of a
    // line (its low end B = cursor - 4 d connects to the line's end).
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::monorail, false, {80, 80}, {80, 84}, 3), std::nullopt);
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::bridge_rail, false, {60, 60}, {60, 64}, 3), false);
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::bridge_road, false, {60, 70}, {62, 74}, 5),
                 std::nullopt);
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::tunnel_rail, false, {90, 30}, {92, 34}, 2),
                 std::nullopt);
    const MapCell line{30, 90};
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::rail, false, line, step(*doc, line, 1, 3), 3));
    const auto written_before = layers(doc->network());
    same_as_game(*doc, slope_command(false, 1, false, step(*doc, line, 1, 7), 3));
    CHECK(layers(doc->network()) != written_before);

    // Station and bus stop, EXPAND / REDUCE, then remove everything again.
    same_as_game(*doc, station_command(false, 1, false, cursor, 3));
    REQUIRE(doc->network().stations.active(0));
    same_as_game(*doc, sc::StationStage{.station = 0, .expand = 1, .view_level = 3});
    same_as_game(*doc, sc::StationStage{.station = 0, .expand = 0, .view_level = 3});
    // Bus stop type 3: track direction c = 5, so the road cell is cursor + 5 (the road runs along 3 / 7).
    const MapCell stop_road = step(*doc, road, 3, 2);
    same_as_game(*doc, station_command(true, 3, false, step(*doc, stop_road, 1), 3));
    REQUIRE(doc->network().bus_stops.active(0));
    same_as_game(*doc, station_command(false, 1, true, cursor, 3));
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::road, true, road, step(*doc, road, 3, 6), 3));
    same_as_game(*doc, track_drag_command(tables, tr::TrackTool::rail, true, branch, step(*doc, branch, 0, 1), 3));
}

TEST_CASE("transport tools: demolish picks the game tool that removes the piece", "[editor][transport]") {
    auto doc = blank();
    const auto& tables = doc->network().tables;
    const MapCell s{50, 50};
    REQUIRE(doc->execute(SimCommand{track_drag_command(tables, tr::TrackTool::road, false, s, step(*doc, s, 5, 3), 3)})
                .ok());
    const MapCell mid = step(*doc, s, 5, 1);
    const auto c = demolish_command(*doc, mid, 3, Strictness::game_rules);
    REQUIRE(c.has_value());
    const auto* sim = std::get_if<SimCommand>(&*c);
    REQUIRE(sim != nullptr);
    const auto* drag = std::get_if<sc::TrackDrag>(&sim->command);
    REQUIRE(drag != nullptr);
    CHECK(drag->tool == static_cast<int>(tr::TrackTool::road));
    CHECK(drag->remove == 1);
    REQUIRE(doc->execute(*c).ok());
    CHECK(doc->map().track_sprite(mid.x, mid.y, 3) == tr::kNoSprite);
    CHECK(doc->map().track_sprite(s.x, s.y, 3) != tr::kNoSprite);
    CHECK_FALSE(demolish_command(*doc, {90, 90}, 3, Strictness::game_rules).has_value());
}

TEST_CASE("dry runs change nothing and name the cells", "[editor][transport]") {
    auto doc = blank();
    const std::string hash = doc->state_hash();
    const auto& tables = doc->network().tables;
    const CommandPreview p =
        doc->try_command(SimCommand{track_drag_command(tables, tr::TrackTool::rail, false, {40, 40}, {44, 40}, 3)});
    CHECK(p.result.ok());
    CHECK(p.cells.size() == 5);
    CHECK(doc->state_hash() == hash);
    CHECK(doc->history().cursor() == 0);
    CHECK_FALSE(doc->try_command(SetHeight{.x = 1, .y = 1, .height = 12}).result.ok());
}

TEST_CASE("portals only in the map-edge band, format tier", "[editor][transport]") {
    CHECK(is_map_edge_cell(5, 0));
    CHECK(is_map_edge_cell(5, 127));
    CHECK(is_map_edge_cell(0, 10));
    CHECK(is_map_edge_cell(1, 11));
    CHECK_FALSE(is_map_edge_cell(2, 11));
    CHECK(is_map_edge_cell(127, 11));
    CHECK(is_map_edge_cell(126, 10));
    CHECK_FALSE(is_map_edge_cell(125, 10));
    CHECK_FALSE(is_map_edge_cell(64, 2));
    CHECK_FALSE(is_map_edge_cell(64, 64));
    CHECK(needs_format_tier(SetPortal{.x = 0, .y = 10}));
    CHECK_FALSE(needs_format_tier(SetPortal{.x = 0, .y = 10, .remove = 1}));
    CHECK(needs_format_tier(SetTrackPiece{}));
    CHECK_FALSE(needs_format_tier(SimCommand{sc::TrackDrag{}}));

    auto doc = blank();
    CHECK(doc->execute(SetPortal{.x = 64, .y = 64, .level = 3}).refusal == Refusal::invalid_argument);
    REQUIRE(doc->execute(SetPortal{.x = 0, .y = 10, .level = 3}).ok());
    CHECK(doc->map().track_sprite(0, 10, 3) == 0x08);
    REQUIRE(doc->execute(SetTrackPiece{.x = 127, .y = 11, .level = 3, .sprite = 0x41}).ok());
    CHECK(doc->execute(SetPortal{.x = 127, .y = 11, .level = 3}).refusal == Refusal::occupied);
    CHECK(doc->execute(SetPortal{.x = 127, .y = 11, .level = 3, .remove = 1}).refusal == Refusal::invalid_argument);
    REQUIRE(doc->execute(SetPortal{.x = 0, .y = 10, .level = 3, .remove = 1}).ok());
    CHECK(doc->map().track_sprite(0, 10, 3) == tr::kNoSprite);
    const auto f = validate(*doc, {.track_kinds = true});
    CHECK(count(f, "B-PORTAL-EDGE") == 0);
    REQUIRE(doc->execute(SetTrackSprite{.x = 64, .y = 64, .level = 3, .sprite = 0x08}).ok());
    CHECK(count(validate(*doc, {.track_kinds = true}), "B-PORTAL-EDGE") == 1);

    // The game's own portal tool also builds in the last two screen rows of the level (rows 6 and 7 at level 3).
    REQUIRE(doc->execute(SetTrackSprite{.x = 64, .y = 64, .level = 3, .sprite = tr::kNoSprite}).ok());
    CHECK(doc->execute(SetPortal{.x = 64, .y = 8, .level = 3}).refusal == Refusal::invalid_argument);
    REQUIRE(doc->execute(SetPortal{.x = 64, .y = 7, .level = 3}).ok());
    CHECK(count(validate(*doc, {.track_kinds = true}), "B-PORTAL-EDGE") == 0);
}

TEST_CASE("raw track pieces keep the AP / PB records in step", "[editor][transport]") {
    auto doc = blank();
    const auto ap_key = [&](std::size_t i) {
        const auto& ap = doc->network().ap;
        return std::array<int, 3>{ap[i * tr::kApBytes], ap[i * tr::kApBytes + 1], ap[i * tr::kApBytes + 2]};
    };
    REQUIRE(doc->execute(SetTrackPiece{.x = 20, .y = 20, .level = 3, .sprite = 0x52}).ok());
    CHECK(ap_key(0) == std::array<int, 3>{20, 20, 3});
    // Another switch on the same cell keeps the record; a straight removes it.
    REQUIRE(doc->execute(SetTrackPiece{.x = 20, .y = 20, .level = 3, .sprite = 0x55}).ok());
    CHECK(ap_key(0) == std::array<int, 3>{20, 20, 3});
    REQUIRE(doc->execute(SetTrackPiece{.x = 20, .y = 20, .level = 3, .sprite = 0x41}).ok());
    CHECK(ap_key(0)[0] == 0);
    REQUIRE(doc->execute(SetTrackPiece{.x = 21, .y = 21, .level = 4, .sprite = 0x8E}).ok());
    CHECK(doc->network().pb[0] == 21);
    REQUIRE(doc->execute(SetTrackPiece{.x = 21, .y = 21, .level = 4, .sprite = 0xFF}).ok());
    CHECK(doc->network().pb[0] == 0);
    // No record possible at x = 0; a full AP table refuses before the map changes.
    CHECK(doc->execute(SetTrackPiece{.x = 0, .y = 30, .level = 3, .sprite = 0x50}).refusal ==
          Refusal::invalid_argument);
    for (int i = 0; i < static_cast<int>(tr::kApRecords); ++i) {
        REQUIRE(doc->execute(SetTrackPiece{.x = 1 + i % 120, .y = 40 + i / 120 * 2, .level = 2, .sprite = 0x50}).ok());
    }
    const std::string hash = doc->state_hash();
    CHECK(doc->execute(SetTrackPiece{.x = 5, .y = 60, .level = 3, .sprite = 0x50}).refusal == Refusal::table_full);
    CHECK(doc->state_hash() == hash);
    CHECK(count(validate(*doc, {.track_kinds = true}), "B-JUNCTION-RECORD") == 0);
}

TEST_CASE("repair_junctions removes stray records and adds missing ones", "[editor][transport]") {
    auto doc = blank();
    // A switch without a record (raw sprite edit) and a record without its switch.
    REQUIRE(doc->execute(SetTrackSprite{.x = 30, .y = 30, .level = 3, .sprite = 0x51}).ok());
    REQUIRE(doc->execute(SetTrackPiece{.x = 31, .y = 30, .level = 3, .sprite = 0x51}).ok());
    REQUIRE(doc->execute(SetTrackSprite{.x = 31, .y = 30, .level = 3, .sprite = 0x41}).ok());
    auto f = validate(*doc, {.track_kinds = true});
    CHECK(count(f, "B-JUNCTION-RECORD") == 1);
    CHECK(count(f, "F-JUNCTION-CELL") == 1);
    const Result r = doc->execute(RepairJunctions{});
    REQUIRE(r.ok());
    CHECK(r.message.find("AP: 1 removed, 1 added") != std::string::npos);
    f = validate(*doc, {.track_kinds = true});
    CHECK(count(f, "B-JUNCTION-RECORD") + count(f, "F-JUNCTION-CELL") == 0);
    CHECK(doc->network().ap[0] == 30);
    // Running it again changes nothing.
    const std::string hash = doc->state_hash();
    REQUIRE(doc->execute(RepairJunctions{}).ok());
    CHECK(doc->state_hash() == hash);
}

TEST_CASE("station and stop names in the game font", "[editor][transport]") {
    auto doc = blank();
    const auto& tables = doc->network().tables;
    const MapCell cursor{40, 40};
    const MapCell row = step(*doc, cursor, 7);
    REQUIRE(
        doc->execute(SimCommand{track_drag_command(tables, tr::TrackTool::rail, false, row, step(*doc, row, 5, 4), 3)})
            .ok());
    REQUIRE(doc->execute(SimCommand{station_command(false, 1, false, cursor, 3)}).ok());
    REQUIRE(doc->network().stations.active(0));
    REQUIRE(doc->execute(SetStopName{.bus = 0, .record = 0, .name = "Köln Süd"}).ok());
    const auto& st = doc->network().stations;
    const std::string expected = "KgLN ShD";  // umlauts as the font's codes g (Ö) and h (Ü)
    for (std::size_t k = 0; k < 16; ++k) {
        CHECK(st.byte(0, 0x10 + k) == (k < expected.size() ? static_cast<std::uint8_t>(expected[k]) : 0));
    }
    CHECK(doc->execute(SetStopName{.bus = 0, .record = 0, .name = "ABCDEFGHIJKLMNOPQ"}).refusal ==
          Refusal::invalid_argument);
    CHECK(doc->execute(SetStopName{.bus = 0, .record = 0, .name = "Zoo {1}"}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetStopName{.bus = 0, .record = 0, .name = ""}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetStopName{.bus = 1, .record = 0, .name = "BUS"}).refusal == Refusal::invalid_argument);
    REQUIRE(doc->execute(SetStopName{.bus = 0, .record = 0, .name = "SIXTEEN CHARS 16"}).ok());
    CHECK(st.byte(0, 0x1F) == '6');
}

TEST_CASE("transport commands round-trip through the journal form", "[editor][transport]") {
    const std::vector<Command> commands{SetPortal{.x = 0, .y = 10, .level = 2, .remove = 1},
                                        SetTrackPiece{.x = 3, .y = 4, .level = 5, .sprite = 0x8E},
                                        SetStopName{.bus = 1, .record = 2, .name = "MARKT"}, RepairJunctions{}};
    for (const Command& c : commands) {
        std::string error;
        const auto back = from_json(to_json(c), error);
        INFO(to_string(c) << " " << error);
        REQUIRE(back.has_value());
        CHECK(to_string(*back) == to_string(c));
    }
}

TEST_CASE("validator rules 4.5-4.7 stay green after random tool sequences", "[editor][transport][validator]") {
    std::size_t stations_seen = 0;
    std::size_t junctions_seen = 0;
    for (const Strictness tier : {Strictness::game_rules, Strictness::format_only}) {
        for (std::uint32_t seed = 1; seed <= 6; ++seed) {
            auto doc = blank();
            const auto& tables = doc->network().tables;
            Rand r{seed * 2654435761U + static_cast<std::uint32_t>(tier)};
            for (int n = 0; n < 60; ++n) {
                const MapCell a{r.in(6, 120), r.in(6, 120)};
                const MapCell b = step(*doc, a, r.in(0, 7), r.in(0, 8));
                const bool remove = r.in(0, 4) == 0;
                const int level = r.in(0, 5) == 0 ? r.in(1, 6) : 3;
                Command c = SimCommand{sc::SetViewLevel{}};
                switch (r.in(0, tier == Strictness::format_only ? 11 : 8)) {
                    case 0:
                    case 1:
                        c = SimCommand{
                            track_drag_command(tables, static_cast<tr::TrackTool>(r.in(0, 6)), remove, a, b, level)};
                        break;
                    case 2:
                        c = SimCommand{slope_command(r.in(0, 1) == 1, r.in(1, 4), remove, a, level)};
                        break;
                    case 3:
                        c = SimCommand{station_command(r.in(0, 1) == 1, r.in(0, 7), remove, a, level)};
                        break;
                    case 4:
                        c = SimCommand{sc::StationStage{.station = r.in(0, 3), .expand = r.in(0, 1), .view_level = 3}};
                        break;
                    case 5:
                        if (const auto d = demolish_command(*doc, a, level, tier)) {
                            c = *d;
                        }
                        break;
                    case 6:
                        c = SetStopName{.bus = r.in(0, 1), .record = r.in(0, 3), .name = "HALT " + std::to_string(n)};
                        break;
                    case 7:
                        c = RepairJunctions{};
                        break;
                    case 8: {
                        // A straight rail line with a station of type 1 on it (track row = cursor + 7, along 5).
                        doc->begin("line");
                        (void)doc->execute(SimCommand{
                            track_drag_command(tables, tr::TrackTool::rail, false, a, step(*doc, a, 5, 6), 3)});
                        c = SimCommand{station_command(false, 1, false, step(*doc, a, 3), 3)};
                        break;
                    }
                    case 9:
                        c = SetPortal{.x = r.in(0, 1) == 0 ? 0 : 127,
                                      .y = r.in(0, 127),
                                      .level = level,
                                      .remove = remove ? 1 : 0};
                        break;
                    default: {
                        static constexpr std::array<int, 6> kPieces{0x41, 0x43, 0x50, 0x5A, 0x8E, 0xFF};
                        c = SetTrackPiece{.x = a.x,
                                          .y = a.y,
                                          .level = level,
                                          .sprite = kPieces[static_cast<std::size_t>(r.in(0, 5))]};
                        break;
                    }
                }
                if (needs_format_tier(c) && tier == Strictness::game_rules) {
                    if (doc->in_transaction()) {
                        doc->commit();
                    }
                    continue;
                }
                doc->begin(std::string{name(c)});
                (void)doc->execute(c);
                doc->commit();
                if (doc->in_transaction()) {
                    doc->commit();  // the "line" transaction of case 8
                }
                for (std::size_t i = 0; i < doc->network().stations.count() && doc->network().stations.active(i); ++i) {
                    ++stations_seen;
                }
                junctions_seen += doc->network().ap[0] != 0 ? 1U : 0U;
            }
            const auto findings = validate(*doc, {.track_kinds = true});
            for (const Finding& f : findings) {
                INFO("tier " << strictness_name(tier) << " seed " << seed << ": " << f.rule << " (" << f.x << ", "
                             << f.y << ") " << f.message);
                CHECK(f.severity != Severity::error);
                if (tier == Strictness::game_rules) {
                    CHECK(f.rule != "B-JUNCTION-RECORD");
                    CHECK(f.rule != "B-PORTAL-EDGE");
                }
            }
            // Undo of the whole sequence gives back the blank map.
            while (doc->undo()) {
            }
            CHECK(doc->state_hash() == blank()->state_hash());
        }
    }
    // The sequences did build stations and switches (else the rules would pass trivially).
    CHECK(stations_seen > 0);
    CHECK(junctions_seen > 0);
}
