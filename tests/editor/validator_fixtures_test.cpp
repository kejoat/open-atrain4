// Validator fixtures (roadmap M9.10 / M9.12): one good and one bad synthetic fixture for every rule of the catalogue,
// in one table, so a new rule without fixtures fails the coverage check. The good fixture must not report the rule,
// the bad one must report it with the catalogue's severity. Rules that need the EXE tables run with the synthetic
// construction tables (tests/sim/build_test_util.hpp) on maps built with the editor's tools. Synthetic data only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/save/save_set.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
namespace sc = oa4::sim::cmd;
namespace tr = oa4::sim::transport;
using oa4::save::SaveFile;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

constexpr std::size_t cell(int x, int y) {
    return static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x);
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

void write_file(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// A map folder to patch byte-wise: the blank template (or `doc`) saved into its own temporary folder.
class Folder {
public:
    Folder(std::string_view name, bool bad, Document* doc = nullptr, bool sidecar = true) {
        dir_ = oa4::test::unique_root("oa4-validator-fixtures") / std::string(name) / (bad ? "bad" : "good");
        fs::remove_all(dir_);
        if (doc != nullptr) {
            REQUIRE(doc->save(dir_).ok());
        } else {
            REQUIRE(Document::create_blank(test_tables(), 3, "FIXTURE")->save(dir_).ok());
        }
        if (!sidecar) {
            fs::remove(dir_ / "OPENA4.JSON");
        }
    }
    [[nodiscard]] const fs::path& dir() const { return dir_; }
    const Folder& patch(SaveFile f, std::size_t offset, std::initializer_list<std::uint8_t> bytes) const {
        const fs::path path = dir_ / std::string(oa4::save::file_spec(f).name);
        auto data = read_file(path);
        REQUIRE(offset + bytes.size() <= data.size());
        std::ranges::copy(bytes, data.begin() + static_cast<std::ptrdiff_t>(offset));
        write_file(path, data);
        return *this;
    }
    [[nodiscard]] std::uint8_t byte(SaveFile f, std::size_t offset) const {
        return read_file(dir_ / std::string(oa4::save::file_spec(f).name)).at(offset);
    }
    [[nodiscard]] std::vector<Finding> validate(const Tables& tables = test_tables(), bool kinds = true) const {
        oa4::save::IoReport report;
        const auto doc = Document::open(dir_, tables, report);
        return oa4::editor::validate(*doc, {.track_kinds = kinds});
    }

private:
    fs::path dir_;
};

MapCell step(const Document& doc, MapCell c, int d, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(doc.network().tables, c.x, c.y, d);
        c = {p.x, p.y};
    }
    return c;
}

// A rail line with station 0 built by the game's tools and, with `train`, train 0 (3 cars) placed on it with a
// schedule entry for station 0.
std::unique_ptr<Document> line_map(bool train) {
    auto doc = Document::create_blank(test_tables(), 3, "LINE");
    const auto& tables = doc->network().tables;
    const MapCell cursor{40, 40};
    const MapCell row = step(*doc, cursor, 7);
    REQUIRE(
        doc->execute(SimCommand{track_drag_command(tables, tr::TrackTool::rail, false, row, step(*doc, row, 5, 12), 3)})
            .ok());
    REQUIRE(doc->execute(SimCommand{station_command(false, 1, false, cursor, 3)}).ok());
    if (train) {
        REQUIRE(doc->execute(SimCommand{sc::VehicleBuy{.slot = 0, .model = 18, .cars = 3}}).ok());
        REQUIRE(doc->execute(SimCommand{place_command(0, step(*doc, row, 5, 9), 3)}).ok());
        REQUIRE(
            doc->execute(SimCommand{sc::ScheduleSet{.slot = 0, .stop = 0, .departure = 9, .pm = 0, .turn = 0}}).ok());
    }
    return doc;
}

// A catalogue row 9 with a tower sprite at `level`, used by cell (6, 6); the counts stay consistent.
void tower_cell(const Folder& f, std::uint8_t level, std::uint8_t ma) {
    f.patch(SaveFile::db, 9 * 16 + level, {0x96})
        .patch(SaveFile::mb, cell(6, 6), {9})
        .patch(SaveFile::dc, 2 * 9, {1, 0})
        .patch(SaveFile::dc, 2, {0xFF, 0x3F})
        .patch(SaveFile::ma, cell(6, 6), {ma});
}

// Vehicle `slot` on the map with one car at (x, y, 3).
void vehicle(const Folder& f, std::size_t slot, std::uint8_t model, std::uint8_t x, std::uint8_t y) {
    constexpr std::size_t kRec = 64;
    f.patch(SaveFile::at, slot * kRec, {0x01, model})
        .patch(SaveFile::at, slot * kRec + 2, {x, y, 3})
        .patch(SaveFile::at, slot * kRec + 0x17, {1})
        .patch(SaveFile::at, slot * kRec + 0x1C, {2});
}

using Fixture = std::function<std::vector<Finding>(bool bad)>;

// rule id -> fixture; `bad` selects the variant.
std::map<std::string_view, Fixture> fixtures() {
    std::map<std::string_view, Fixture> m;
    m["F-FOLDER-FILES"] = [](bool bad) {
        const Folder f("folder", bad);
        if (bad) {
            fs::remove(f.dir() / "DB.DAT");
        }
        return validate_folder(f.dir());
    };
    m["F-TERRAIN-SPREAD"] = [](bool bad) {
        const Folder f("terrain", bad);
        f.patch(SaveFile::mh, cell(10, 10), {static_cast<std::uint8_t>(bad ? 20 : 16)});
        return f.validate();
    };
    m["F-CELLTYPE-RANGE"] = [](bool bad) {
        const Folder f("celltype", bad);
        f.patch(SaveFile::mr, 2 * cell(4, 5) + 1, {static_cast<std::uint8_t>(bad ? 0x20 : 0x10)});
        return f.validate();
    };
    const auto catalogue = [](std::string_view name, bool bad, bool uncounted) {
        const Folder f(name, bad);
        f.patch(SaveFile::mb, cell(7, 8), {5}).patch(SaveFile::dc, 2 * 5, {1, 0}).patch(SaveFile::dc, 2, {0xFF, 0x3F});
        if (bad) {
            f.patch(SaveFile::dc, uncounted ? 2 * 5 : 2 * 9, {static_cast<std::uint8_t>(uncounted ? 0 : 4), 0});
        }
        return f.validate();
    };
    m["F-CATALOGUE-UNCOUNTED"] = [=](bool bad) { return catalogue("uncounted", bad, true); };
    m["F-DC-MISMATCH"] = [=](bool bad) { return catalogue("dc", bad, false); };
    m["F-TRACK-KIND"] = [](bool bad) {
        const Folder f("trackkind", bad);
        f.patch(SaveFile::dr, 3 * 12, {0x40}).patch(SaveFile::mr, 2 * cell(2, 2), {3, 0});
        Tables t = test_tables();
        t.transport.set_u8(0x1D32U + 0x40U, bad ? 0x7F : 0xFE);  // kind 127 unknown; -2 a support piece
        return f.validate(t);
    };
    m["F-TOWER-RANGE"] = [](bool bad) {
        const Folder f("tower-range", bad);
        tower_cell(f, 12, bad ? 0x33 : 0x11);  // level 12 with 4 storeys / 2 storeys (12 + 2 + 1 = 15)
        return f.validate();
    };
    m["F-TOWER-STACK"] = [](bool bad) {
        const Folder f("tower-stack", bad);
        tower_cell(f, 3, 0x11);
        if (bad) {
            f.patch(SaveFile::db, 9 * 16 + 5, {0x01});
        }
        return f.validate();
    };
    m["B-TOWER-GROWTH"] = [](bool bad) {
        const Folder f("tower-growth", bad);
        tower_cell(f, 3, bad ? 0x13 : 0x11);
        return f.validate();
    };
    m["B-MA-NO-TOWER"] = [](bool bad) {
        const Folder f("ma-no-tower", bad);
        tower_cell(f, 3, 0x11);
        if (bad) {
            f.patch(SaveFile::ma, cell(20, 20), {0x91});
        }
        return f.validate();
    };
    constexpr std::size_t kAs = 60;
    constexpr std::size_t kAp = 7;
    m["F-STOP-DENSE"] = [=](bool bad) {
        const Folder f("stop-dense", bad);
        f.patch(SaveFile::as, 0, {5, 5}).patch(SaveFile::as, kAs, {9, 9});
        if (bad) {
            f.patch(SaveFile::as, 0, {0, 0});
        }
        return f.validate();
    };
    m["F-STOP-POSITION"] = [](bool bad) {
        const Folder f("stop-position", bad);
        f.patch(SaveFile::sb, 0, {3, static_cast<std::uint8_t>(bad ? 0xF0 : 0x10)});
        return f.validate();
    };
    m["F-STOP-NAME"] = [](bool bad) {
        const Folder f("stop-name", bad);
        f.patch(SaveFile::as, 0, {5, 5}).patch(SaveFile::as, 0x10, {static_cast<std::uint8_t>(bad ? 0x01 : 'A'), 'B'});
        return f.validate();
    };
    m["F-STOP-DUPLICATE"] = [=](bool bad) {
        const Folder f("stop-duplicate", bad);
        f.patch(SaveFile::as, 0, {9, 9, 3, 0x17})
            .patch(SaveFile::as, kAs, {9, static_cast<std::uint8_t>(bad ? 9 : 12), 3, 0x17});
        return f.validate();
    };
    m["F-STOP-STAGE"] = [](bool bad) {
        const Folder f("stop-stage", bad);
        f.patch(SaveFile::as, 0, {9, 9, 3, 0x17})
            .patch(SaveFile::as, 0x3A, {static_cast<std::uint8_t>(bad ? 0x05 : 0x01), 0});
        return f.validate(test_tables(), false);  // P = 1 without the station track: F-STOP-PIECE needs the tables
    };
    m["B-STATION-SIZE"] = [](bool bad) {
        const Folder f("station-size", bad);
        // An expanded station (stage 3): type 1 (small) is the bad one, type 5 (large) the good one.
        f.patch(SaveFile::as, 0, {9, 9, 3, static_cast<std::uint8_t>(bad ? 0x17 : 0x57)})
            .patch(SaveFile::as, 0x3A, {0x75, 0});
        return f.validate(test_tables(), false);
    };
    m["F-STOP-PIECE"] = [](bool bad) {
        auto doc = line_map(false);
        const Folder f("stop-piece", bad, doc.get());
        if (bad) {
            f.patch(SaveFile::sb, 0, {7, 7, 3, 0x05});  // a bus stop record on a cell without the stop sprite
        }
        return f.validate();
    };
    m["F-JUNCTION-TERMINATOR"] = [=](bool bad) {
        const Folder f("junction-terminator", bad);
        f.patch(SaveFile::ap, 0, {5, 5, 3});
        if (bad) {
            f.patch(SaveFile::ap, kAp * 3, {8, 9, 3});  // record 3 behind two free records
        }
        return f.validate();
    };
    m["F-JUNCTION-POSITION"] = [](bool bad) {
        const Folder f("junction-position", bad);
        f.patch(SaveFile::pb, 0, {static_cast<std::uint8_t>(bad ? 250 : 6), 6, 3});
        return f.validate();
    };
    m["F-JUNCTION-DUPLICATE"] = [=](bool bad) {
        const Folder f("junction-duplicate", bad);
        f.patch(SaveFile::ap, 0, {5, 5, 3}).patch(SaveFile::ap, kAp, {static_cast<std::uint8_t>(bad ? 5 : 6), 5, 3});
        return f.validate();
    };
    m["F-JUNCTION-CELL"] = [](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "JUNCTION");
        REQUIRE(doc->execute(SetTrackPiece{.x = 90, .y = 20, .level = 3, .sprite = 0x50}).ok());  // with its record
        const Folder f("junction-cell", bad, doc.get());
        if (bad) {
            f.patch(SaveFile::ap, kAp, {5, 5, 3});  // a record on plain ground
        }
        return f.validate();
    };
    m["B-JUNCTION-RECORD"] = [](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "JUNCTION");
        // The raw sprite edit keeps no record; the format-tier piece tool adds it.
        const Result r = bad ? doc->execute(SetTrackSprite{.x = 5, .y = 5, .level = 3, .sprite = 0x52})
                             : doc->execute(SetTrackPiece{.x = 5, .y = 5, .level = 3, .sprite = 0x52});
        REQUIRE(r.ok());
        return validate(*doc, {.track_kinds = true});
    };
    m["B-PORTAL-EDGE"] = [](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "PORTAL");
        REQUIRE(doc->execute(SetTrackSprite{.x = bad ? 40 : 1, .y = 40, .level = 3, .sprite = 0x08}).ok());
        return validate(*doc, {.track_kinds = true});
    };
    m["F-VEHICLE-RECORD"] = [](bool bad) {
        const Folder f("vehicle-record", bad);
        vehicle(f, 0, static_cast<std::uint8_t>(bad ? 50 : 1), 10, 10);  // a bus model in a train slot
        return f.validate(test_tables(), false);
    };
    m["F-VEHICLE-CELL"] = [](bool bad) {
        const Folder f("vehicle-cell", bad);
        vehicle(f, 0, 1, static_cast<std::uint8_t>(bad ? 200 : 10), 10);
        return f.validate(test_tables(), false);
    };
    m["F-VEHICLE-OVERLAP"] = [](bool bad) {
        const Folder f("vehicle-overlap", bad);
        vehicle(f, 0, 1, 10, 10);
        vehicle(f, 1, 2, static_cast<std::uint8_t>(bad ? 10 : 11), 10);
        return f.validate(test_tables(), false);
    };
    // Car 1 of the placed train moved three columns off the line: no piece there, no neighbour of cars 0 and 2.
    const auto off_line = [](std::string_view name, bool bad) {
        auto doc = line_map(true);
        const std::uint8_t x = doc->network().vehicles[0].cars[1].x;
        const Folder f(name, bad, doc.get());
        if (bad) {
            f.patch(SaveFile::at, 0x02 + 3, {static_cast<std::uint8_t>(x + 3)});
        }
        return f.validate();
    };
    m["F-VEHICLE-PIECE"] = [=](bool bad) { return off_line("vehicle-piece", bad); };
    m["F-VEHICLE-CHAIN"] = [=](bool bad) { return off_line("vehicle-chain", bad); };
    m["B-VEHICLE-FLAGS"] = [](bool bad) {
        auto doc = line_map(true);
        const Folder f("vehicle-flags", bad, doc.get());
        if (bad) {
            f.patch(SaveFile::at, 0, {static_cast<std::uint8_t>(f.byte(SaveFile::at, 0) | 0x20U)});  // freight bit
        }
        return f.validate();
    };
    m["B-SCHEDULE-DEPARTURE"] = [](bool bad) {
        auto doc = line_map(true);
        const Folder f("schedule-departure", bad, doc.get());
        if (bad) {
            f.patch(SaveFile::as, 0x2A, {0xEC});  // nibble 12 for train 0 at station 0
        }
        return f.validate();
    };
    m["F-SUBSIDIARY-TABLE"] = [](bool bad) {
        const Folder f("subsidiaries", bad);
        f.patch(SaveFile::av, 0x0E14, {1, 0})
            .patch(SaveFile::av, 0x0994, {static_cast<std::uint8_t>(bad ? 200 : 7), 6});
        return f.validate();
    };
    m["F-AV-SCENARIO"] = [](bool bad) {
        const Folder f("av-scenario", bad);
        f.patch(SaveFile::av, 0, {static_cast<std::uint8_t>(bad ? 11 : 10), 0});
        return f.validate();
    };
    m["F-AV-NAME"] = [](bool bad) {
        const Folder f("av-name", bad);
        f.patch(SaveFile::av, 0x20, {static_cast<std::uint8_t>(bad ? 0x01 : 'G')});
        return f.validate();
    };
    m["F-AV-ZOOM"] = [](bool bad) {
        const Folder f("av-zoom", bad);
        f.patch(SaveFile::av, 0x54, {static_cast<std::uint8_t>(bad ? 0 : 2), 0});
        return f.validate();
    };
    m["F-AV-CHECK"] = [](bool bad) {
        const Folder f("av-check", bad);
        if (bad) {
            f.patch(SaveFile::av, 0x46, {static_cast<std::uint8_t>(f.byte(SaveFile::av, 0x46) + 1)});
        }
        return f.validate();
    };
    m["R-REMAKE-OPTIONS"] = [](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "REMAKE");
        if (bad) {
            oa4::save::Json info = oa4::save::Json::object();
            oa4::save::Json remake = oa4::save::Json::object();
            remake.set("start_cash", oa4::save::Json::number(5'000'000));
            info.set("remake_only", std::move(remake));
            doc->set_map_info(std::move(info));
        }
        return validate(*doc);
    };
    m["R-DERIVED-LOCAL"] = [](bool bad) {
        const Folder f("derived", bad, nullptr, !bad);  // without the editor's sidecar: opened as an original
        return f.validate();
    };
    // --- Super Projects (SP.2, SP.3) and the unlimited catalogue (M9.16): rules that reached main beside M9.12 ---
    // The AV record of project p: seven words at 0x12CA + 0x16 p (state, flag, L, P, H), super-projects.md 2.
    constexpr std::size_t kProject0 = 0x12CA;
    constexpr std::size_t kProject1 = 0x12CA + 0x16;
    m["B-PROJECT-WORDS"] = [=](bool bad) {
        const Folder f("project-words", bad);
        f.patch(SaveFile::av, kProject0 + 0x02, {static_cast<std::uint8_t>(bad ? 2 : 0), 0});  // flag 0..1
        return f.validate();
    };
    m["F-PROJECT-RECORD"] = [=](bool bad) {
        const Folder f("project-record", bad);
        f.patch(SaveFile::av, kProject0, {static_cast<std::uint8_t>(bad ? 3 : 0), 0});  // state 0..2
        return f.validate();
    };
    m["B-PROJECT-NEGATIVE"] = [=](bool bad) {
        const Folder f("project-negative", bad);
        // State 0 with a picked level and a cost line far below zero (quirk 2).
        f.patch(SaveFile::av, kProject0 + 0x04, {3, 0})
            .patch(SaveFile::av, kProject0 + 0x0E, {0, static_cast<std::uint8_t>(bad ? 0x80 : 0)});
        return f.validate();
    };
    // Project 1 under construction from (40, 6), 3 cells.
    const auto building = [] {
        auto doc = Document::create_blank(test_tables(), 3, "PROJECT");
        REQUIRE(doc->execute(SetSuperProject{.project = 1, .flag = 1, .x = 40, .y = 6, .state = 1, .cells = 3}).ok());
        return doc;
    };
    m["F-PROJECT-TRAIN"] = [=](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "PROJECT");
        REQUIRE(doc->execute(SetSuperProject{.project = 0, .flag = 0, .x = 127, .y = 30, .state = 2}).ok());
        const Folder f("project-train", bad, doc.get());
        if (bad) {
            f.patch(SaveFile::av, kProject0, {1, 0});  // under construction, but its train is on the map
        }
        return f.validate();
    };
    m["B-PROJECT-LINE"] = [=](bool bad) {
        auto doc = building();
        if (bad) {
            const oa4::sim::SuperProject& r = doc->av().state.super_projects[1];
            // A portal at the start of a line under construction.
            REQUIRE(doc->execute(SetTrackSprite{.x = 40, .y = 6, .level = r.level + 1, .sprite = 0x08}).ok());
        }
        return validate(*doc, {.track_kinds = true});
    };
    m["B-PROJECT-DUPLICATE"] = [=](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "PROJECT");
        REQUIRE(doc->execute(SetSuperProject{.project = 0, .flag = 0, .x = 127, .y = 30, .state = 1, .cells = 2}).ok());
        const Folder f("project-duplicate", bad, doc.get());
        if (bad) {
            // Project 1 gets the same words as project 0 (the editor refuses that, a foreign file may hold it).
            for (std::size_t k = 0; k < 0x0E; ++k) {
                f.patch(SaveFile::av, kProject1 + k, {f.byte(SaveFile::av, kProject0 + k)});
            }
        }
        return f.validate();
    };
    m["B-PROJECT-STALL"] = [=](bool bad) {
        auto doc = building();
        if (bad) {
            // The cell after the head is taken (MA set): the next build step is blocked.
            const oa4::sim::SuperProject r = doc->av().state.super_projects[1];
            const tr::Cell n = tr::neighbour(doc->network().tables, r.hx, r.hy, 5);
            REQUIRE(doc->execute(SetBuildingState{.x = n.x, .y = n.y, .value = 1}).ok());
        }
        return validate(*doc, {.track_kinds = true});
    };
    m["R-UNLIMITED-CATALOGUE"] = [](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "UNLIMITED");
        REQUIRE(doc->set_unlimited_catalogue(true).ok());
        // Distinct stacks (sprites below 0x80: no tower rules) until more than 511 are in use.
        for (int i = 0; bad && catalogue_usage(doc->map()).db_used <= tr::kCellTypes; ++i) {
            REQUIRE(i < 2000);
            Stack s{};
            s.fill(tr::kNoSprite);
            s[3] = static_cast<std::uint8_t>(i & 0x7F);
            s[4] = static_cast<std::uint8_t>(0x10 + (i >> 7));
            REQUIRE(doc->execute(SetCellStack{.x = i % 128, .y = 2 + i / 128, .stack = stack_to_hex(s)}).ok());
        }
        return validate(*doc);
    };
    m["R-EXTRA-BUSES"] = [](bool bad) {
        auto doc = Document::create_blank(test_tables(), 3, "EXTRABUS");
        if (bad) {
            REQUIRE(doc->execute(SimCommand{sc::VehicleBuy{.slot = 52, .model = 44, .cars = 1}}).ok());
        }
        return validate(*doc);
    };
    return m;
}

std::size_t count(const std::vector<Finding>& v, std::string_view id) {
    return static_cast<std::size_t>(std::ranges::count(v, id, &Finding::rule));
}

}  // namespace

TEST_CASE("validator fixtures: a good and a bad fixture for every rule", "[editor][validator]") {
    const auto table = fixtures();
    for (const RuleInfo& rule : rule_catalogue()) {
        INFO(rule.id);
        const auto it = table.find(rule.id);
        REQUIRE(it != table.end());  // a new rule needs its fixtures here
        const auto good = it->second(false);
        for (const Finding& f : good) {
            if (f.rule == rule.id) {
                INFO("good fixture: (" << f.x << ", " << f.y << ") " << f.message);
                CHECK(false);
            }
        }
        const auto bad = it->second(true);
        CHECK(count(bad, rule.id) >= 1);
        for (const Finding& f : bad) {
            if (f.rule == rule.id) {
                INFO("bad fixture: (" << f.x << ", " << f.y << ") " << f.message);
                CHECK(f.severity == rule.severity);
            }
        }
    }
    CHECK(table.size() == rule_catalogue().size());  // no fixture for a rule that no longer exists
}
