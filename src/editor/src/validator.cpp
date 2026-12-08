#include "oa4/editor/validator.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <system_error>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/portal.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::editor {
namespace {

namespace tr = sim::transport;
using save::SaveFile;

constexpr RuleTier F = RuleTier::format;
constexpr RuleTier B = RuleTier::buildable;
constexpr RuleTier R = RuleTier::remake_only;
constexpr Severity kErr = Severity::error;
constexpr Severity kWarn = Severity::warning;
constexpr Severity kInfo = Severity::info;

// id, tier, severity, spec, summary, oddity, needs_tables
constexpr std::array<RuleInfo, 46> kRules{{
    {"F-FOLDER-FILES", F, kErr, "map-editor.md 4.10; saves.md 1",
     "all 13 files (16 for a save) are present with exactly their sizes", false, false},
    {"F-TERRAIN-SPREAD", F, kErr, "map-editor.md 4.1; maps.md Terrain",
     "the four corners of a cell differ by at most 4 quarter levels, otherwise the original draws no terrain", false,
     false},
    {"F-CELLTYPE-RANGE", F, kErr, "map-editor.md 4.2; saves.md 8",
     "cell type below 512 (MR bit 13 clear): DB has 512 rows, more would read into DC", false, false},
    {"F-CATALOGUE-UNCOUNTED", F, kErr, "map-editor.md 4.2",
     "a cell uses a DB or DR row whose DC count is 0 (the next setter call may overwrite the row)", false, false},
    {"F-DC-MISMATCH", F, kErr, "map-editor.md 4.2, E7; saves.md 8",
     "DC differs from the recount of MB/MR (Goteborg, Como and Vancouver have known differences); stays while the "
     "document is unchanged, an edited document gets it repaired on save (E7)",
     true, false},
    {"F-TRACK-KIND", F, kErr, "map-editor.md 4.5; transport.md 3.3",
     "a track piece of the map has a kind outside the known set (-99, -98, -8..13; -2..-8 are support pieces, not "
     "errors); needs the EXE tables",
     false, true},
    {"F-TOWER-RANGE", F, kErr, "map-editor.md 4.4; maps.md Office towers",
     "tower storeys and roof stay within levels 0 to 15 (L + n + 1 <= 15)", false, false},
    {"F-TOWER-STACK", F, kErr, "map-editor.md 4.4; maps.md Office towers",
     "no other DB sprite above a tower in the same stack (drawn 16 pixels too low)", false, false},
    {"F-STOP-DENSE", F, kErr, "map-editor.md 4.6; saves.md 6",
     "AS and SB records in use come first: no record in use after a free one (no anchor at x = 0)", false, false},
    {"F-STOP-POSITION", F, kErr, "map-editor.md 4.6; saves.md 6", "station and bus stop cells lie inside the map",
     false, false},
    {"F-STOP-NAME", F, kErr, "map-editor.md 4.6; saves.md 6", "station and stop names have no control characters",
     false, false},
    {"F-STOP-DUPLICATE", F, kErr, "map-editor.md 4.6; transport.md 3.8.4a",
     "no two AS (or SB) records with the same key (x, y, level): the record lookup finds only the first", false, false},
    {"F-STOP-STAGE", F, kErr, "map-editor.md 4.6; transport.md 3.8.4a",
     "the platform word of a station (AS +0x3A/+0x3B) is a stage value: 0x0001, 0x0075 or 0x1D75 (0 after a refused "
     "build); a small station may also hold 0x0035, its one expansion with tweak.larger_country_station",
     false, false},
    {"F-STOP-PIECE", F, kErr, "map-editor.md 4.6; transport.md 3.8.4a-b",
     "a built station has its station track piece (0x80..0x83) at anchor + c, a bus stop its stop sprite (0xD8..0xDF) "
     "at its cell and level; needs the EXE tables",
     false, true},
    {"F-JUNCTION-TERMINATOR", F, kErr, "map-editor.md 4.7; saves.md 7",
     "AP and PB end at the first record with byte 0 = 0: nothing may follow it", false, false},
    {"F-JUNCTION-POSITION", F, kErr, "map-editor.md 4.7; saves.md 7", "junction record cells lie inside the map", false,
     false},
    {"F-JUNCTION-DUPLICATE", F, kErr, "map-editor.md 4.7; transport.md 3.5",
     "no two AP (or PB) records with the same key (x, y, level)", false, false},
    {"F-JUNCTION-CELL", F, kErr, "map-editor.md 4.7; transport.md 3.8.2a",
     "a junction record stands on a junction piece of its table: AP on a rail switch 0x50..0x5F, PB on the road "
     "junction 0x8E, at the record's level",
     true, false},
    {"B-STATION-SIZE", B, kWarn, "map-editor.md 4.6; ui.md 16.6; manual-rules.md 4.2",
     "a small station (type 0..3, the country station) keeps stage 1: the game's station window offers EXPAND / "
     "REDUCE only for large stations (type 4..7), the remake rule tweak.larger_country_station one expansion; no "
     "shipped map has an expanded small station",
     false, false},
    {"B-JUNCTION-RECORD", B, kWarn, "map-editor.md 4.7; transport.md 3.8.2a",
     "every junction piece (x >= 1) has its record, as the game's tools create it (else vehicles always take the "
     "default direction)",
     true, false},
    {"B-PORTAL-EDGE", B, kWarn, "map-editor.md 4.5; transport.md 4.5",
     "map-edge portals (track piece 0x08) stand only in the edge band, the two outermost columns and rows (x or y 0, "
     "1, 126, 127), or where the game's portal tool puts them: the last two screen rows the view shows of the level",
     true, false},
    {"F-VEHICLE-RECORD", F, kErr, "map-editor.md 4.8; saves.md 5",
     "model matches the slot (trains 1..42, buses 43..52, Super Project 53..54), 1..5 cars, state 0..6, name ends "
     "with NUL",
     false, false},
    {"F-VEHICLE-CELL", F, kErr, "map-editor.md 4.8; transport.md 4.1", "cars of a vehicle on the map stand inside it",
     false, false},
    {"F-VEHICLE-OVERLAP", F, kErr, "map-editor.md 4.8", "no two vehicles share a cell", false, false},
    {"F-VEHICLE-PIECE", F, kErr, "map-editor.md 4.8; transport.md 3.3, 6.2",
     "every car of a vehicle on the map stands on a track piece its class can drive (route_next has an exit, portals "
     "count) at the car's level; needs the EXE tables",
     false, true},
    {"F-VEHICLE-CHAIN", F, kErr, "map-editor.md 4.8; transport.md 4.3, 4.5",
     "the cars of a vehicle on the map stand in order on neighbouring cells (car j + 1 next to car j, or on its cell "
     "while the train shrinks into a portal); needs the EXE tables",
     false, true},
    {"B-VEHICLE-FLAGS", B, kWarn, "map-editor.md 4.8; transport.md 4.1, 6.1",
     "AT flag bit 5 (freight) is set exactly for the freight models 33..42, as the purchase writes it", false, false},
    {"B-SCHEDULE-DEPARTURE", B, kWarn, "map-editor.md 4.8; transport.md 4.6, 4.8",
     "the departure nibble of every vehicle at every station or stop is 0..11, 14 or 15 (12 and 13 have no UI path; "
     "their stop length is undefined)",
     false, false},
    {"F-PROJECT-RECORD", F, kErr, "super-project.md 3; super-projects.md 2, 9",
     "Super Project words: state 0..2; a project under construction or finished has flag 0..1, L 3 or 4, a start the "
     "dialog can produce (row 6 or column 0 / 127, P = start - 6 rows) and its head H on the line inside the map",
     false, false},
    {"B-PROJECT-WORDS", B, kWarn, "super-projects.md 2, 4.3",
     "a Super Project in state 0 has flag 0..1 and L -1, 3 or 4 (the values the dialog writes; 0 in a zeroed record)",
     true, false},
    {"F-PROJECT-TRAIN", F, kErr, "super-projects.md 6; transport.md 6.3",
     "slot 50 / 51 holds the project train (model 53 / 54, on the map) exactly when the HGV / Schwebebahn is finished, "
     "and is empty otherwise",
     false, false},
    {"B-PROJECT-LINE", B, kWarn, "super-projects.md 5.2, 6, 9",
     "the cells of a project line from the start to the head hold a piece on the track level L + 1; a finished line "
     "has its map-edge portals 0x08 at both ends, a line under construction none",
     false, false},
    {"B-PROJECT-DUPLICATE", B, kWarn, "super-projects.md 4.5",
     "two accepted projects differ in direction and start (the original's ACCEPT refuses a second one)", false, false},
    {"B-PROJECT-STALL", B, kWarn, "super-projects.md 5.3",
     "a project under construction can build its next cell on the current map (else it waits until the cell is "
     "free; a blocked start cell waits for good)",
     false, false},
    {"B-PROJECT-NEGATIVE", B, kWarn, "super-projects.md 4.4 quirk 2",
     "the cost lines of a picked project sum to at most 32,767 (else the total is negative and ACCEPT credits it)",
     false, false},
    {"F-SUBSIDIARY-TABLE", F, kErr, "map-editor.md 4.3; saves.md 4.2",
     "at most 512 subsidiaries; the entries counted by the categories lie inside the map", false, false},
    {"F-AV-SCENARIO", F, kErr, "map-editor.md 4.9; saves.md 11", "scenario number 1..10 (0 marks an unused slot)",
     false, false},
    {"F-AV-NAME", F, kErr, "map-editor.md 4.9; saves.md 4.2", "map name without control characters", false, false},
    {"F-AV-ZOOM", F, kErr, "map-editor.md 4.9; saves.md 4.2; maps.md \"Camera limits\"",
     "zoom of both map windows (AV 0x0054, 0x0056) is 1 or 2 (0 stops the original with R6003 divide by 0 at the "
     "first map draw)",
     false, false},
    {"F-AV-CHECK", F, kWarn, "map-editor.md 4.9; saves.md 4.5",
     "check value equals the original's formula (never read by the game; Paris is off by 10)", true, false},
    {"B-TOWER-GROWTH", B, kWarn, "map-editor.md 4.4; saves.md 9",
     "storeys built <= target storeys (else the hourly scan never grows the tower)", true, false},
    {"B-MA-NO-TOWER", B, kWarn, "map-editor.md 4.4; saves.md 9",
     "MA is 0 on cells without a tower sprite (town growth reads it)", true, false},
    {"R-REMAKE-OPTIONS", R, kInfo, "map-editor.md 5.3, E6",
     "the map sets remake-only options (start cash, date): DOSBox ignores them", false, false},
    {"R-DERIVED-LOCAL", R, kInfo, "map-editor.md 5.3, E5",
     "the map is derived from an original map: it stays local and cannot be packaged", false, false},
    {"R-UNLIMITED-CATALOGUE", R, kInfo, "map-editor.md E7; saves.md 13; roadmap M9.16",
     "the map uses more than 511 cell stacks (unlimited catalogue): it is saved in the remake-only extension, the "
     "original lists it as an empty slot, and the DOSBox / package exports refuse it (an error for a folder)",
     false, false},
    {"R-EXTRA-BUSES", R, kWarn, "map-editor.md 4.8; transport.md 4.1; roadmap #377, #382",
     "buses 21..30 (slots 52..61, Modern rule 'more buses') are in use: a plain original map (MAPnn export) has no "
     "slots for them and drops them; they survive only in the remake's own formats",
     false, false},
}};

class Collector {
public:
    explicit Collector(bool downgrade) : downgrade_(downgrade) {}

    void add(std::string_view id, int x, int y, std::string message, std::optional<Severity> force = std::nullopt) {
        const RuleInfo* rule = find_rule(id);
        if (rule == nullptr) {
            OA4_LOG_ERROR("editor.validate", "unknown rule id '{}'", id);
            return;
        }
        std::size_t& n = counts_[rule->id];
        ++n;
        if (n > kPerRuleCap) {
            return;  // summarised by finish()
        }
        Severity s = rule->severity;
        if (downgrade_ && rule->oddity) {
            s = Severity::info;
        }
        if (force) {
            s = *force;
        }
        out_.push_back({.rule = rule->id, .severity = s, .x = x, .y = y, .message = std::move(message)});
    }

    std::vector<Finding> finish() {
        for (const auto& [id, n] : counts_) {
            if (n > kPerRuleCap) {
                const RuleInfo* rule = find_rule(id);
                Severity s = rule->severity;
                if (downgrade_ && rule->oddity) {
                    s = Severity::info;
                }
                out_.push_back(
                    {.rule = rule->id,
                     .severity = s,
                     .x = -1,
                     .y = -1,
                     .message = std::format("{} more findings of this rule are not listed", n - kPerRuleCap)});
            }
        }
        // Catalogue order, then reading order of the cells; findings without a cell first within their rule.
        const auto rank = [](std::string_view id) { return static_cast<std::size_t>(find_rule(id) - kRules.data()); };
        std::ranges::stable_sort(out_, [&](const Finding& a, const Finding& b) {
            const std::size_t ra = rank(a.rule);
            const std::size_t rb = rank(b.rule);
            if (ra != rb) {
                return ra < rb;
            }
            return std::pair{a.y, a.x} < std::pair{b.y, b.x};
        });
        return std::move(out_);
    }

private:
    static constexpr std::size_t kPerRuleCap = 200;
    bool downgrade_;
    std::map<std::string_view, std::size_t> counts_;
    std::vector<Finding> out_;
};

bool in_map(int x, int y) noexcept {
    return x >= 0 && x < tr::kMapSize && y >= 0 && y < tr::kMapSize;
}

int clamp_coord(int v) noexcept {
    return std::clamp(v, 0, tr::kMapSize - 1);
}

bool is_tower_sprite(std::uint8_t s) noexcept {
    return s >= 0x96 && s <= 0xA7;
}

void check_terrain(const tr::MapLayers& m, Collector& c) {
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const int xo = x + (y & 1);
            const std::array<int, 4> h{m.height_raw(clamp_coord(xo), clamp_coord(y - 1)) & 0x3F,
                                       m.height_raw(x, y) & 0x3F, m.height_raw(clamp_coord(x + 1), y) & 0x3F,
                                       m.height_raw(clamp_coord(xo), clamp_coord(y + 1)) & 0x3F};
            const auto [lo, hi] = std::ranges::minmax(h);
            if (hi - lo > 4) {
                c.add("F-TERRAIN-SPREAD", x, y,
                      std::format("corner heights {} {} {} {} (top, left, right, bottom) differ by {} quarters (max 4)",
                                  h[0], h[1], h[2], h[3], hi - lo));
            }
        }
    }
}

// `repaired_on_save`: the document is edited, so save() repairs wrong counters (E7): a warning, not an error.
// With the unlimited catalogue in use (M9.16) the counts are derived (recounted on load and save): no F-DC-MISMATCH.
void check_catalogue(const tr::MapLayers& m, Collector& c, bool repaired_on_save) {
    // Cells per catalogue row, first cell kept for the jump.
    std::vector<int> type_cell(m.cell_types(), -1);
    std::array<int, tr::kTrackEntries> track_cell{};
    track_cell.fill(-1);
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const std::size_t i = tr::MapLayers::index(x, y);
            if ((m.mr[i] & 0x2000U) != 0) {
                c.add("F-CELLTYPE-RANGE", x, y,
                      std::format("MR 0x{:04x} has bit 13 set: cell type {} is outside DB (0..511)", m.mr[i],
                                  m.mb[i] + (((m.mr[i] >> 12U) & 3U) << 8U)));
                continue;  // the type below is not a DB row
            }
            const std::size_t type = m.cell_type(x, y);
            const std::size_t track = m.mr[i] & 0x3FFU;
            if (type >= type_cell.size()) {
                c.add("F-CELLTYPE-RANGE", x, y,
                      std::format("cell type {} is outside the {} DB rows (unlimited catalogue)", type,
                                  type_cell.size()));
                continue;
            }
            if (type_cell[type] < 0) {
                type_cell[type] = static_cast<int>(i);
            }
            if (track_cell[track] < 0) {
                track_cell[track] = static_cast<int>(i);
            }
        }
    }
    const auto at = [](int i) { return std::pair{i % tr::kMapSize, i / tr::kMapSize}; };
    for (std::size_t t = 0; t < type_cell.size(); ++t) {
        if (type_cell[t] >= 0 && m.type_count(t) == 0) {
            const auto [x, y] = at(type_cell[t]);
            c.add("F-CATALOGUE-UNCOUNTED", x, y, std::format("cell type {} (DB row) is used but DC[{}] = 0", t, t));
        }
    }
    for (std::size_t t = 0; t < tr::kTrackEntries; ++t) {
        if (track_cell[t] >= 0 && m.dc[tr::kCellTypes + t] == 0) {
            const auto [x, y] = at(track_cell[t]);
            c.add("F-CATALOGUE-UNCOUNTED", x, y,
                  std::format("track entry {} (DR row) is used but DC[{}] = 0", t, tr::kCellTypes + t));
        }
    }
    if (m.extended()) {
        return;  // derived counts (M9.16)
    }
    // E7: the recount works on a copy; Document::save repairs what differs.
    tr::MapLayers recount = m;
    recount.recount();
    for (std::size_t k = 0; k < m.dc.size(); ++k) {
        if (m.dc[k] == recount.dc[k]) {
            continue;
        }
        const bool is_type = k < tr::kCellTypes;
        const std::size_t row = is_type ? k : k - tr::kCellTypes;
        const int cell = is_type ? type_cell[row] : track_cell[row];
        const auto [x, y] = cell >= 0 ? at(cell) : std::pair{-1, -1};
        c.add("F-DC-MISMATCH", x, y,
              std::format("DC[{}] ({} {}) is {}, the recount gives {}{}", k, is_type ? "cell type" : "track entry", row,
                          m.dc[k], recount.dc[k], repaired_on_save ? "; repaired on save (E7)" : ""),
              repaired_on_save ? std::optional{Severity::warning} : std::nullopt);
    }
}

void check_tracks(const Document& doc, Collector& c) {
    const tr::MapLayers& m = doc.map();
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            for (int level = 0; level < tr::kDrLevels; ++level) {
                const std::uint8_t t = m.track_sprite(x, y, level);
                if (t == tr::kNoSprite) {
                    continue;
                }
                const int kind = doc.network().tables.track_kind(t);
                // transport.md 3.1: -2..-8 are not drivable but valid (bridge and tunnel supports).
                const bool known = (kind >= -8 && kind <= 13) || kind == -98 || kind == -99;
                if (!known) {
                    c.add("F-TRACK-KIND", x, y,
                          std::format("track sprite 0x{:02x} at level {} has kind {}", t, level, kind));
                }
            }
        }
    }
}

void check_towers(const tr::MapLayers& m, Collector& c) {
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const std::uint8_t ma = m.ma[tr::MapLayers::index(x, y)];
            int tower_level = -1;
            for (int level = 0; level < tr::kDbLevels; ++level) {
                if (is_tower_sprite(m.cell_sprite(x, y, level))) {
                    tower_level = level;
                    break;
                }
            }
            if (tower_level < 0) {
                if (ma != 0) {
                    c.add("B-MA-NO-TOWER", x, y, std::format("MA 0x{:02x} on a cell without a tower sprite", ma));
                }
                continue;
            }
            const int built = ma & 7;
            const int target = (ma >> 4) & 7;
            const int storeys = built + 1;
            if (tower_level + storeys + 1 > 15) {
                c.add("F-TOWER-RANGE", x, y,
                      std::format("tower at level {} with {} storeys: the roof would be at level {} (max 15)",
                                  tower_level, storeys, tower_level + storeys));
            }
            for (int level = tower_level + 1; level < tr::kDbLevels; ++level) {
                const std::uint8_t s = m.cell_sprite(x, y, level);
                if (s != tr::kNoSprite) {
                    c.add("F-TOWER-STACK", x, y,
                          std::format("sprite 0x{:02x} at level {} above the tower (level {})", s, level, tower_level));
                    break;
                }
            }
            if (built > target) {
                c.add("B-TOWER-GROWTH", x, y,
                      std::format("MA 0x{:02x}: {} storeys built, target {}", ma, built, target));
            }
        }
    }
}

// Stage values of the platform word (DS:0x4872 / 0x4880, transport.md 3.8.4a); 0 = the record of a refused build.
constexpr std::array<std::uint16_t, 4> kPlatformWords{0x0000, 0x0001, 0x0075, 0x1D75};

// The 4.6 rules that need the map: stage values and the pieces the records point at.
void check_stop_pieces(const tr::Network& net, bool bus, bool with_tables, Collector& c) {
    const tr::StopTable& t = bus ? net.bus_stops : net.stations;
    const std::string_view what = bus ? "SB" : "AS";
    std::vector<std::array<int, 3>> keys;
    for (std::size_t i = 0; i < t.count() && t.active(i); ++i) {
        const int x = t.x(i);
        const int y = t.y(i);
        const int level = t.level(i);
        if (!in_map(x, y)) {
            continue;
        }
        const std::array<int, 3> key{x, y, level};
        if (std::ranges::find(keys, key) != keys.end()) {
            c.add("F-STOP-DUPLICATE", x, y,
                  std::format("{} record {}: key ({}, {}, L{}) is used twice", what, i, x, y, level));
        }
        keys.push_back(key);
        const auto platform = static_cast<std::uint16_t>(t.byte(i, 0x3A) | (t.byte(i, 0x3B) << 8U));
        const bool country = platform == tr::kCountryExpanded && t.size_class(i) < 4;  // #220
        if (!bus && !country && std::ranges::find(kPlatformWords, platform) == kPlatformWords.end()) {
            c.add("F-STOP-STAGE", x, y,
                  std::format("AS record {}: platform word 0x{:04x} is no stage value", i, platform));
        }
        if (!bus && platform > 0x0001 && t.size_class(i) < 4) {
            c.add("B-STATION-SIZE", x, y,
                  std::format("AS record {}: small station (type {}) with platform word 0x{:04x}", i, t.size_class(i),
                              platform));
        }
        if (!with_tables) {
            continue;
        }
        if (bus) {
            const std::uint8_t s = net.map.cell_sprite(x, y, level);
            if (s < 0xD8 || s > 0xDF) {
                c.add("F-STOP-PIECE", x, y,
                      std::format("SB record {}: sprite {:#04x} at L{} is no bus stop (0xD8..0xDF)", i, s, level));
            }
        } else if (platform != 0) {
            const tr::Cell row = tr::neighbour(net.tables, x, y, t.byte(i, tr::kStopKind) & 0x0F);
            const std::uint8_t p = net.map.track_sprite(row.x, row.y, level);
            if (!in_map(row.x, row.y) || p < 0x80 || p > 0x83) {
                c.add("F-STOP-PIECE", x, y,
                      std::format("AS record {}: track piece {:#04x} at ({}, {}) L{} is no station track", i, p, row.x,
                                  row.y, level));
            }
        }
    }
}

void check_stops(const tr::StopTable& t, std::string_view what, Collector& c) {
    bool free_seen = false;
    for (std::size_t i = 0; i < t.count(); ++i) {
        if (!t.active(i)) {
            free_seen = true;
            continue;
        }
        const int x = t.x(i);
        const int y = t.y(i);
        if (free_seen) {
            c.add("F-STOP-DENSE", in_map(x, y) ? x : -1, in_map(x, y) ? y : -1,
                  std::format("{} record {} is in use after a free record", what, i));
        }
        if (!in_map(x, y)) {
            c.add("F-STOP-POSITION", -1, -1, std::format("{} record {} at ({}, {}) is outside the map", what, i, x, y));
        }
        for (std::size_t k = 0x10; k < 0x20; ++k) {
            const std::uint8_t ch = t.byte(i, k);
            if (ch != 0 && ch < 0x20) {
                c.add(
                    "F-STOP-NAME", in_map(x, y) ? x : -1, in_map(x, y) ? y : -1,
                    std::format("{} record {}: control character 0x{:02x} at name position {}", what, i, ch, k - 0x10));
                break;
            }
        }
    }
}

void check_junctions(const std::vector<std::uint8_t>& bytes, std::size_t stride, std::string_view what, Collector& c) {
    const std::size_t n = bytes.size() / stride;
    bool ended = false;
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t* r = bytes.data() + i * stride;
        if (ended) {
            if (std::ranges::any_of(std::span(r, stride), [](std::uint8_t b) { return b != 0; })) {
                c.add("F-JUNCTION-TERMINATOR", in_map(r[0], r[1]) ? r[0] : -1, in_map(r[0], r[1]) ? r[1] : -1,
                      std::format("{} record {} follows the terminating record", what, i));
            }
            continue;
        }
        if (r[0] == 0) {
            ended = true;
            continue;
        }
        if (!in_map(r[0], r[1])) {
            c.add("F-JUNCTION-POSITION", -1, -1,
                  std::format("{} record {} at ({}, {}) is outside the map", what, i, r[0], r[1]));
        }
    }
}

// The 4.7 rules that need the map: duplicates, records on junction pieces, pieces with records; and the portals of
// 4.5.
void check_junction_cells(const tr::Network& net, Collector& c) {
    const tr::MapLayers& m = net.map;
    for (const JunctionTable table : {JunctionTable::ap, JunctionTable::pb}) {
        const bool road = table == JunctionTable::pb;
        const std::vector<std::uint8_t>& bytes = road ? net.pb : net.ap;
        const std::size_t stride = road ? tr::kPbBytes : tr::kApBytes;
        const std::string_view what = road ? "PB" : "AP";
        std::vector<std::array<int, 3>> keys;
        for (std::size_t i = 0; i < bytes.size() / stride; ++i) {
            const std::uint8_t* r = bytes.data() + i * stride;
            if (r[0] == 0) {
                break;
            }
            const std::array<int, 3> key{r[0], r[1], r[2]};
            if (!in_map(key[0], key[1])) {
                continue;  // F-JUNCTION-POSITION
            }
            if (std::ranges::find(keys, key) != keys.end()) {
                c.add("F-JUNCTION-DUPLICATE", key[0], key[1],
                      std::format("{} record {}: key ({}, {}, L{}) is used twice", what, i, key[0], key[1], key[2]));
            }
            keys.push_back(key);
            const std::uint8_t t = m.track_sprite(key[0], key[1], key[2]);
            if (junction_table(t) != table) {
                c.add("F-JUNCTION-CELL", key[0], key[1],
                      std::format("{} record {} at L{}: piece {:#04x} is no {}", what, i, key[2], t,
                                  road ? "road junction (0x8E)" : "rail switch (0x50..0x5F)"));
            }
        }
        for (int y = 0; y < tr::kMapSize; ++y) {
            for (int x = 1; x < tr::kMapSize; ++x) {
                for (int level = 0; level < tr::kDrLevels; ++level) {
                    const std::uint8_t t = m.track_sprite(x, y, level);
                    if (junction_table(t) == table &&
                        std::ranges::find(keys, std::array<int, 3>{x, y, level}) == keys.end()) {
                        c.add("B-JUNCTION-RECORD", x, y,
                              std::format("junction piece {:#04x} at L{} has no {} record", t, level, what));
                    }
                }
            }
        }
    }
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            for (int level = 0; level < tr::kDrLevels; ++level) {
                if (m.track_sprite(x, y, level) == 0x08 && !tr::in_portal_band(x, y, level)) {
                    c.add("B-PORTAL-EDGE", x, y,
                          std::format("portal (0x08) at L{} is not in the map-edge band", level));
                }
            }
        }
    }
}

// #387: the MAPnn export writes the original's 20 bus slots only.
void check_extra_buses(const tr::Network& net, Collector& c) {
    for (std::size_t slot = 0; slot < net.vehicles.size(); ++slot) {
        if (net.vehicles[slot].model != 0 && tr::is_bus_slot(static_cast<unsigned>(slot)) && slot >= 52) {
            c.add("R-EXTRA-BUSES", -1, -1,
                  std::format("slot {} (bus {}) is not part of the original map format: a MAPnn export drops it", slot,
                              slot - 52 + 21));
        }
    }
}

void check_vehicles(const tr::Network& net, Collector& c) {
    std::map<std::pair<int, int>, std::size_t> occupied;
    for (std::size_t slot = 0; slot < net.vehicles.size(); ++slot) {
        const tr::Vehicle& v = net.vehicles[slot];
        if (v.model == 0) {
            continue;
        }
        const bool train = tr::is_train_slot(static_cast<unsigned>(slot));
        const bool bus = tr::is_bus_slot(static_cast<unsigned>(slot));  // 52..61: buses 21..30 (#377)
        const bool ok_model = train ? v.model <= 42
                              : bus ? (v.model >= 43 && v.model <= 52)
                                    : (v.model >= 53 && v.model <= 54);
        if (!ok_model) {
            c.add("F-VEHICLE-RECORD", -1, -1, std::format("slot {}: model {} does not fit the slot", slot, v.model));
        }
        if (v.cars_n < 1 || v.cars_n > tr::kCarsMax) {
            c.add("F-VEHICLE-RECORD", -1, -1, std::format("slot {}: {} cars (1..{})", slot, v.cars_n, tr::kCarsMax));
        }
        if (v.state > 6) {
            c.add("F-VEHICLE-RECORD", -1, -1, std::format("slot {}: state {} (0..6)", slot, v.state));
        }
        if (v.name.back() != 0) {
            c.add("F-VEHICLE-RECORD", -1, -1, std::format("slot {}: the name is not NUL-terminated", slot));
        }
        if (!v.on_map() || (v.flags & tr::kFlagOutside) != 0) {
            continue;
        }
        for (unsigned j = 0; j < v.n(); ++j) {
            const tr::Car& car = v.cars[j];
            if (!in_map(car.x, car.y)) {
                c.add("F-VEHICLE-CELL", -1, -1,
                      std::format("slot {}: car {} at ({}, {}) is outside the map", slot, j, car.x, car.y));
                continue;
            }
            const auto [it, fresh] = occupied.try_emplace({car.x, car.y}, slot);
            if (!fresh && it->second != slot) {
                c.add("F-VEHICLE-OVERLAP", car.x, car.y,
                      std::format("slots {} and {} share the cell ({}, {})", it->second, slot, car.x, car.y));
            }
        }
    }
}

// The 4.8 rules that need the EXE tables: the pieces the cars stand on and the order of the cars.
void check_vehicle_track(const tr::Network& net, Collector& c) {
    for (std::size_t slot = 0; slot < net.vehicles.size(); ++slot) {
        const tr::Vehicle& v = net.vehicles[slot];
        if (v.model == 0 || !v.on_map() || (v.flags & tr::kFlagOutside) != 0) {
            continue;
        }
        const int cls = tr::vehicle_class(v.model);
        for (unsigned j = 0; j < v.n(); ++j) {
            const tr::Car& car = v.cars[j];
            if (!in_map(car.x, car.y)) {
                continue;  // F-VEHICLE-CELL
            }
            const int level = car.level & 15;
            const std::uint8_t t = net.map.track_sprite(car.x, car.y, level);
            bool drivable = net.tables.track_kind(t) == tr::kKindPortal;
            for (int d = 0; d < 8 && !drivable && t != tr::kNoSprite; ++d) {
                drivable = tr::route_next(net.tables, cls, t, d) != -1;
            }
            if (!drivable) {
                c.add("F-VEHICLE-PIECE", car.x, car.y,
                      std::format("slot {} (model {}, class {}): car {} at L{} stands on piece {:#04x} (kind {})", slot,
                                  v.model, cls, j, level, t, net.tables.track_kind(t)));
            }
            if (j == 0) {
                continue;
            }
            const tr::Car& prev = v.cars[j - 1];
            bool linked = prev.x == car.x && prev.y == car.y;
            for (int d = 0; d < 8 && !linked; ++d) {
                const tr::Cell n = tr::neighbour(net.tables, prev.x, prev.y, d);
                linked = n.x == car.x && n.y == car.y;
            }
            if (!linked) {
                c.add("F-VEHICLE-CHAIN", car.x, car.y,
                      std::format("slot {}: car {} at ({}, {}) is no neighbour of car {} at ({}, {})", slot, j, car.x,
                                  car.y, j - 1, prev.x, prev.y));
            }
        }
    }
}

// Flags and departure nibbles of the vehicles that exist (trains and buses; the Super Project trains have no nibbles
// of their own).
void check_vehicle_schedules(const tr::Network& net, Collector& c) {
    for (std::size_t slot = 0; slot < net.vehicles.size(); ++slot) {
        const tr::Vehicle& v = net.vehicles[slot];
        if (v.model == 0) {
            continue;
        }
        const bool freight_flag = (v.flags & tr::kFlagFreight) != 0;
        if (freight_flag != tr::is_freight_model(v.model)) {
            c.add("B-VEHICLE-FLAGS", -1, -1,
                  std::format("slot {}: model {} with flags {:#04x} (bit 5 is the freight bit of models 33..42)", slot,
                              v.model, v.flags));
        }
        if (tr::is_project_slot(static_cast<unsigned>(slot))) {
            continue;
        }
        const bool bus = tr::is_bus_slot(static_cast<unsigned>(slot));
        const tr::StopTable& t = bus ? net.bus_stops : net.stations;
        for (std::size_t rec = 0; rec < t.count() && t.active(rec); ++rec) {
            const unsigned nibble = tr::stop_fields(net, static_cast<unsigned>(slot), rec).nibble;
            if (nibble == 12 || nibble == 13) {
                c.add(
                    "B-SCHEDULE-DEPARTURE", in_map(t.x(rec), t.y(rec)) ? t.x(rec) : -1,
                    in_map(t.x(rec), t.y(rec)) ? t.y(rec) : -1,
                    std::format("{} record {}: slot {} has departure nibble {}", bus ? "SB" : "AS", rec, slot, nibble));
            }
        }
    }
}

// Super Project words, line, train (super-projects.md 9; design super-project.md 3).
void check_super_projects(const tr::Network& net, const sim::GameState& state, Collector& c) {
    for (std::size_t p = 0; p < sim::kSuperProjects; ++p) {
        const sim::SuperProject& r = state.super_projects[p];
        const tr::Cell s = tr::start_of(r.px, r.py);
        const int sx = in_map(s.x, s.y) ? s.x : -1;
        const int sy = in_map(s.x, s.y) ? s.y : -1;
        const std::string_view name = p == 0 ? "HGV" : "Schwebebahn";
        const tr::Vehicle& v = net.vehicles[tr::kProjectSlot[p]];
        const bool train = v.model != 0;
        const bool train_ok = v.model == tr::kProjectModel[p] && v.on_map();
        if (r.state == 2 ? !train_ok : train) {
            c.add("F-PROJECT-TRAIN", sx, sy,
                  std::format("{} state {}: slot {} holds model {} (flags {:#04x})", name, r.state, tr::kProjectSlot[p],
                              v.model, v.flags));
        }
        if (r.state < 0 || r.state > 2) {
            c.add("F-PROJECT-RECORD", -1, -1, std::format("{}: state {} (0..2)", name, r.state));
            continue;
        }
        if (r.state == 0) {
            // L 0: a zeroed record (the spec template); the new game sets -1 before anything reads it.
            if ((r.flag != 0 && r.flag != 1) || (r.level != -1 && r.level != 0 && r.level != 3 && r.level != 4)) {
                c.add("B-PROJECT-WORDS", -1, -1, std::format("{}: flag {} L {}", name, r.flag, r.level));
            }
            if (r.level > 0 && tr::project_total(static_cast<int>(p), r) < 0) {
                c.add("B-PROJECT-NEGATIVE", sx, sy,
                      std::format("{}: total {} units (lines {}, {}, {}, {}, {})", name,
                                  tr::project_total(static_cast<int>(p), r), r.lines[0], r.lines[1], r.lines[2],
                                  r.lines[3], r.lines[4]));
            }
            continue;
        }
        if ((r.flag != 0 && r.flag != 1) || (r.level != 3 && r.level != 4) ||
            !tr::valid_pick_point(r.flag, r.px, r.py)) {
            c.add("F-PROJECT-RECORD", sx, sy,
                  std::format("{} state {}: flag {} L {} P ({}, {})", name, r.state, r.flag, r.level, r.px, r.py));
            continue;
        }
        // The line from S to H.
        const int d = tr::project_dir(r.flag);
        std::vector<tr::Cell> line;
        tr::Cell cell = s;
        for (int k = 0; k <= 2 * tr::kMapSize && in_map(cell.x, cell.y); ++k) {
            line.push_back(cell);
            if (cell.x == r.hx && cell.y == r.hy) {
                break;
            }
            cell = tr::neighbour(net.tables, cell.x, cell.y, d);
        }
        if (line.empty() || line.back().x != r.hx || line.back().y != r.hy) {
            c.add("F-PROJECT-RECORD", sx, sy,
                  std::format("{}: head ({}, {}) is not on the line from ({}, {}) in direction {}", name, r.hx, r.hy,
                              s.x, s.y, d));
            continue;
        }
        const int top = r.level + 1;
        for (std::size_t k = 0; k + 1 < line.size(); ++k) {
            if (net.map.track_sprite(line[k].x, line[k].y, top) == tr::kNoSprite) {
                c.add("B-PROJECT-LINE", line[k].x, line[k].y,
                      std::format("{}: no piece on level {} of line cell {}", name, top, k));
            }
        }
        const bool portals =
            net.map.track_sprite(s.x, s.y, top) == 0x08 && net.map.track_sprite(r.hx, r.hy, top) == 0x08;
        if (r.state == 2 && !portals) {
            c.add("B-PROJECT-LINE", sx, sy, std::format("{} finished: portals 0x08 missing at the ends", name));
        }
        if (r.state == 1 && net.map.track_sprite(s.x, s.y, top) == 0x08) {
            c.add("B-PROJECT-LINE", sx, sy, std::format("{} under construction: a portal at the start", name));
        }
        const sim::SuperProject& o = state.super_projects[1 - p];
        if (p == 0 && o.state >= 1 && o.flag == r.flag && o.px == r.px && o.py == r.py) {
            c.add("B-PROJECT-DUPLICATE", sx, sy,
                  std::format("both projects start at P ({}, {}) with flag {}", r.px, r.py, r.flag));
        }
        if (r.state == 1) {
            tr::Network copy = net;
            int hx = r.hx;
            int hy = r.hy;
            if (tr::project_build_step(copy, static_cast<int>(p), r.flag, hx, hy, r.level) < 0) {
                c.add("B-PROJECT-STALL", r.hx, r.hy,
                      std::format("{}: the build step after ({}, {}) is blocked now{}", name, r.hx, r.hy,
                                  r.hx == s.x && r.hy == s.y ? " (at the start: for good unless cleared)" : ""));
            }
        }
    }
}

void check_subsidiaries(const sim::city::Subsidiaries& s, Collector& c) {
    const unsigned total = s.total();
    if (total > sim::city::kSubsidiaries) {
        c.add("F-SUBSIDIARY-TABLE", -1, -1, std::format("the categories count {} subsidiaries (max 512)", total));
        return;
    }
    for (unsigned i = 0; i < total; ++i) {
        if (!in_map(s.x[i], s.y[i])) {
            c.add("F-SUBSIDIARY-TABLE", -1, -1,
                  std::format("subsidiary {} at ({}, {}) is outside the map", i, s.x[i], s.y[i]));
        }
    }
}

constexpr std::size_t kAvZoom = 0x0054;  // DS:0x0ECA + 2w, the divisor of map_camera_clamp 1e19:0248

void check_scenario(const Document& doc, Collector& c) {
    const save::AvImage& av = doc.av();
    const unsigned scenario = av.scenario();
    if (scenario < 1 || scenario > 10) {
        c.add("F-AV-SCENARIO", -1, -1, std::format("scenario number {} (1..10)", scenario));
    }
    for (std::size_t i = 0; i < save::av::name_size; ++i) {
        const std::uint8_t ch = av.raw[save::av::name + i];
        if (ch != 0 && (ch < 0x20 || ch == 0x7F)) {
            c.add("F-AV-NAME", -1, -1, std::format("control character 0x{:02x} at name position {}", ch, i));
            break;
        }
    }
    for (std::size_t w = 0; w < 2; ++w) {
        const std::size_t off = kAvZoom + 2 * w;
        const unsigned zoom = static_cast<unsigned>(av.raw[off]) | (static_cast<unsigned>(av.raw[off + 1]) << 8U);
        if (zoom < 1 || zoom > 2) {
            c.add("F-AV-ZOOM", -1, -1, std::format("zoom of map window {} is {} (1 or 2)", w, zoom));
        }
    }
    const auto stored =
        static_cast<std::int16_t>(av.raw[save::av::check_value] | (av.raw[save::av::check_value + 1] << 8U));
    const std::int16_t expected = save::av_check_value(av);
    if (stored != expected) {
        c.add("F-AV-CHECK", -1, -1, std::format("check value {} stored, {} computed", stored, expected));
    }
}

}  // namespace

std::string_view tier_name(RuleTier t) noexcept {
    switch (t) {
        case RuleTier::format:
            return "format";
        case RuleTier::buildable:
            return "buildable";
        case RuleTier::remake_only:
            return "remake-only";
    }
    return "?";
}

std::string_view severity_name(Severity s) noexcept {
    switch (s) {
        case Severity::error:
            return "error";
        case Severity::warning:
            return "warning";
        case Severity::info:
            return "info";
    }
    return "?";
}

std::span<const RuleInfo> rule_catalogue() noexcept {
    return kRules;
}

const RuleInfo* find_rule(std::string_view id) noexcept {
    const auto it = std::ranges::find(kRules, id, &RuleInfo::id);
    return it == kRules.end() ? nullptr : &*it;
}

unsigned count_severity(std::span<const Finding> findings, Severity s) noexcept {
    return static_cast<unsigned>(std::ranges::count(findings, s, &Finding::severity));
}

std::vector<Finding> validate(const Document& doc, const ValidateOptions& options) {
    OA4_LOG_SCOPE("validate", "map={} hash={}", doc.name(), doc.state_hash());
    // E8-style rule: an unchanged original keeps its known oddities as info.
    Collector c(doc.provenance().origin == Origin::original && !doc.edited());
    const tr::MapLayers& m = doc.map();
    check_terrain(m, c);
    check_catalogue(m, c, doc.edited());
    if (options.track_kinds) {
        check_tracks(doc, c);
    }
    check_towers(m, c);
    check_stops(doc.network().stations, "AS", c);
    check_stops(doc.network().bus_stops, "SB", c);
    check_junctions(doc.network().ap, tr::kApBytes, "AP", c);
    check_junctions(doc.network().pb, tr::kPbBytes, "PB", c);
    check_stop_pieces(doc.network(), false, options.track_kinds, c);
    check_stop_pieces(doc.network(), true, options.track_kinds, c);
    check_junction_cells(doc.network(), c);
    check_vehicles(doc.network(), c);
    if (options.track_kinds) {
        check_vehicle_track(doc.network(), c);
    }
    check_vehicle_schedules(doc.network(), c);
    check_extra_buses(doc.network(), c);
    check_super_projects(doc.network(), doc.av().state, c);
    check_subsidiaries(doc.city().state.subs, c);
    check_scenario(doc, c);
    if (doc.map_info().find("remake_only") != nullptr) {
        c.add("R-REMAKE-OPTIONS", -1, -1, "map.json sets remake_only options");
    }
    if (doc.provenance().derived_from_original()) {
        c.add("R-DERIVED-LOCAL", -1, -1,
              std::format("derived from the original map '{}' (E5): local only",
                          formats::game_text_to_utf8(doc.provenance().base_name)));
    }
    if (m.extended()) {
        tr::MapLayers compact = m;
        compact.trim_rows();
        if (!compact.compact_catalogue()) {
            c.add("R-UNLIMITED-CATALOGUE", -1, -1,
                  std::format("{} cell stacks in use ({} DB rows), the original holds {}: saved remake-only",
                              m.used_cell_types(), m.cell_types(), tr::kCellTypes - 1));
        }
    }
    std::vector<Finding> out = c.finish();
    OA4_LOG_DEBUG("editor.validate", "{} findings ({} errors, {} warnings)", out.size(),
                  count_severity(out, Severity::error), count_severity(out, Severity::warning));
    return out;
}

std::vector<Finding> validate_folder(const std::filesystem::path& folder) {
    Collector c(false);
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        c.add("F-FOLDER-FILES", -1, -1, std::format("{} is not a folder", folder.string()));
        return c.finish();
    }
    const bool save_set = std::filesystem::exists(folder / "CI.DAT", ec) ||
                          std::filesystem::exists(folder / "CE.DAT", ec) ||
                          std::filesystem::exists(folder / "CJ.DAT", ec);
    const std::size_t count = save_set ? save::kFileCount : save::kMapFileCount;
    for (std::size_t i = 0; i < count; ++i) {
        const save::FileSpec& spec = save::file_specs()[i];
        const auto path = folder / std::string(spec.name);
        if (!std::filesystem::is_regular_file(path, ec)) {
            c.add("F-FOLDER-FILES", -1, -1, std::format("{} is missing", spec.name));
            continue;
        }
        const auto size = std::filesystem::file_size(path, ec);
        if (!ec && size != spec.size) {
            c.add("F-FOLDER-FILES", -1, -1, std::format("{} has {} bytes, expected {}", spec.name, size, spec.size));
        }
    }
    // M9.16: the files are complete, but the original would list the folder as an empty slot.
    if (const auto ext = save::catalogue_extension(folder)) {
        c.add("R-UNLIMITED-CATALOGUE", -1, -1,
              std::format("OPENA4.JSON holds the remake-only catalogue extension ({} DB rows): the original lists "
                          "this folder as an empty slot",
                          ext->rows),
              Severity::error);
    }
    return c.finish();
}

std::string rules_markdown() {
    std::string text = "| Id | Tier | Severity | Spec | Rule |\n|---|---|---|---|---|\n";
    for (const RuleInfo& r : kRules) {
        std::string note;
        if (r.oddity) {
            note += " *(known oddity of shipped maps: info there)*";
        }
        if (r.needs_tables) {
            note += " *(needs `--exe`)*";
        }
        text += std::format("| `{}` | {} | {} | {} | {}{} |\n", r.id, tier_name(r.tier), severity_name(r.severity),
                            r.spec, r.summary, note);
    }
    return text;
}

}  // namespace oa4::editor
