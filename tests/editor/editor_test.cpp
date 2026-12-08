// Map editor core (src/editor, roadmap M9.2): open/save round trip, transactions, undo/redo by byte diffs, the
// journal and its replay, the blank template, cleared copies and autosave. Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/autosave.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/history.hpp"
#include "oa4/editor/journal.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
namespace sc = oa4::sim::cmd;
namespace tr = oa4::sim::transport;
using oa4::save::SaveFile;

namespace {

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-editor-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

// xorshift32: deterministic noise and random command choices.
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

std::vector<std::uint8_t> noise(std::size_t n, std::uint32_t seed) {
    Rand r{seed * 2654435761U + 1U};
    std::vector<std::uint8_t> v(n);
    for (auto& b : v) {
        b = static_cast<std::uint8_t>(r.next() >> 11U);
    }
    return v;
}

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

// A random command of every family; some are refused on purpose (outside the map, wrong slot, ...).
Command random_command(Rand& r) {
    switch (r.in(0, 9)) {
        case 0:
            return SetHeight{.x = r.in(0, 127), .y = r.in(0, 127), .height = r.in(8, 16)};
        case 1:
            return SetCellSprite{.x = r.in(0, 127),
                                 .y = r.in(0, 127),
                                 .level = r.in(3, 5),
                                 .sprite = r.in(0, 3) == 0 ? 0xFF : r.in(0xB0, 0xBF)};
        case 2:
            return SetTrackSprite{.x = r.in(0, 127),
                                  .y = r.in(0, 127),
                                  .level = r.in(3, 4),
                                  .sprite = r.in(0, 3) == 0 ? 0xFF : r.in(0x40, 0x43)};
        case 3:
            return SetBuildingState{.x = r.in(0, 127), .y = r.in(0, 127), .value = r.in(0, 0xB3)};
        case 4:
            return SetMapName{.name = std::string("MAP ") + std::to_string(r.in(0, 999))};
        case 5:
            return SimCommand{sc::VehicleBuy{.slot = r.in(0, 49), .model = r.in(1, 52), .cars = r.in(1, 5)}};
        case 6:
            return SimCommand{sc::ScheduleMonths{.slot = r.in(0, 31), .mask = r.in(0, 0xFFF)}};
        case 7:
            return SimCommand{sc::TrackDrag{.tool = r.in(0, 1),
                                            .remove = r.in(0, 4) == 0 ? 1 : 0,
                                            .x = r.in(10, 110),
                                            .ys = r.in(10, 110),
                                            .view_level = 3,
                                            .dir = r.in(0, 7) | 1,
                                            .steps = r.in(1, 8)}};
        case 8:
            return SimCommand{sc::VehicleSell{.slot = r.in(0, 49)}};
        default:
            return SetHeight{.x = r.in(-2, 130), .y = r.in(0, 127), .height = r.in(0, 70)};  // often refused
    }
}

// A synthetic map or save folder: noise in every file, so a round trip that touched any byte would show.
oa4::save::SaveSet noise_set(bool save, std::uint32_t seed) {
    oa4::save::SaveSet set(save ? oa4::save::SetKind::save : oa4::save::SetKind::map);
    set.set_save(save);
    for (const oa4::save::FileSpec& spec : oa4::save::file_specs()) {
        set.file(spec.id) = noise(spec.size, seed + static_cast<std::uint32_t>(spec.id));
    }
    if (save) {
        set.set_marker("SAV", {});
    }
    return set;
}

void check_same_files(const fs::path& a, const fs::path& b, bool with_sidecar) {
    for (const auto& entry : fs::directory_iterator(a)) {
        const std::string name = entry.path().filename().string();
        if (!with_sidecar && name == oa4::save::kSidecarFileName) {
            continue;
        }
        INFO(name);
        REQUIRE(fs::exists(b / name));
        CHECK(read_file(entry.path()) == read_file(b / name));
    }
}

}  // namespace

TEST_CASE("editor: open/save no-op round trip is byte-identical", "[editor]") {
    const fs::path dir = temp_dir("roundtrip");
    for (const bool save : {false, true}) {
        INFO("save " << save);
        const fs::path src = dir / (save ? "SAV04" : "MAP04");
        oa4::save::IoReport report;
        noise_set(save, save ? 40U : 20U)
            .write(src, save ? oa4::save::WriteKind::save_folder : oa4::save::WriteKind::map_folder, report);
        REQUIRE(report.ok());

        auto doc = Document::open(src, test_tables(), report);
        REQUIRE(report.ok());
        CHECK(doc->is_save() == save);
        CHECK_FALSE(doc->dirty());
        CHECK(doc->provenance().origin == Origin::original);
        CHECK(doc->provenance().derived_from_original());
        const fs::path a = dir / (save ? "out-save-a" : "out-map-a");
        REQUIRE(doc->save(a).ok());
        check_same_files(src, a, false);  // every game file and the marker; the source had no sidecar
        CHECK(fs::exists(a / oa4::save::kSidecarFileName));

        // With the editor's sidecar the second round trip is identical in every file, OPENA4.JSON included.
        auto again = Document::open(a, test_tables(), report);
        CHECK(again->state_hash() == doc->state_hash());
        CHECK(again->provenance().origin == Origin::original);
        CHECK(again->provenance().base_sha256 == doc->provenance().base_sha256);
        const fs::path b = dir / (save ? "out-save-b" : "out-map-b");
        REQUIRE(again->save(b).ok());
        check_same_files(a, b, true);
        check_same_files(b, a, true);
    }
}

TEST_CASE("editor: undo of N random commands restores the state hash; redo replays them", "[editor]") {
    auto doc = Document::create_blank(test_tables(), 3, "UNDO TEST");
    const std::string h0 = doc->state_hash();
    std::vector<std::string> hashes{h0};  // hash after every undo step
    Rand r{12345};
    unsigned refused = 0;
    unsigned sim_ok = 0;
    for (int i = 0; i < 300; ++i) {
        const std::size_t steps_before = doc->history().cursor();
        if (r.in(0, 3) == 0) {
            doc->begin("stroke " + std::to_string(i));
            const int n = r.in(2, 5);
            for (int k = 0; k < n; ++k) {
                refused += doc->execute(random_command(r)).ok() ? 0U : 1U;
            }
            REQUIRE(doc->commit());
        } else {
            const Command c = random_command(r);
            const Result res = doc->execute(c);
            refused += res.ok() ? 0U : 1U;
            sim_ok += res.ok() && std::holds_alternative<SimCommand>(c) ? 1U : 0U;
        }
        if (doc->history().cursor() != steps_before) {
            hashes.push_back(doc->state_hash());
        }
    }
    INFO("steps " << hashes.size() - 1 << ", refused " << refused << ", sim commands applied " << sim_ok);
    REQUIRE(hashes.size() > 100);
    CHECK(refused > 0);
    CHECK(sim_ok > 0);
    const std::string final_hash = doc->state_hash();
    for (std::size_t k = hashes.size() - 1; k > 0; --k) {
        REQUIRE(doc->undo());
        REQUIRE(doc->state_hash() == hashes[k - 1]);
    }
    CHECK_FALSE(doc->undo());
    CHECK(doc->state_hash() == h0);
    for (std::size_t k = 1; k < hashes.size(); ++k) {
        REQUIRE(doc->redo());
        REQUIRE(doc->state_hash() == hashes[k]);
    }
    CHECK_FALSE(doc->redo());
    CHECK(doc->state_hash() == final_hash);
    // A new step after an undo drops the redo tail.
    REQUIRE(doc->undo());
    REQUIRE(doc->execute(SetHeight{.x = 5, .y = 5, .height = 13}).ok());
    CHECK_FALSE(doc->can_redo());
}

TEST_CASE("editor: journal replay reproduces the state", "[editor]") {
    auto doc = Document::create_blank(test_tables(), 2, "JOURNAL");
    Rand r{777};
    for (int i = 0; i < 150; ++i) {
        switch (r.in(0, 9)) {
            case 0:
                (void)doc->undo();
                break;
            case 1:
                (void)doc->redo();
                break;
            case 2:
                doc->begin("rolled back");
                (void)doc->execute(random_command(r));
                (void)doc->execute(random_command(r));
                REQUIRE(doc->rollback());
                break;
            case 3:
                doc->begin("group");
                (void)doc->execute(random_command(r));
                doc->begin("nested");
                (void)doc->execute(random_command(r));
                REQUIRE(doc->commit());
                REQUIRE(doc->commit());
                break;
            default:
                (void)doc->execute(random_command(r));
        }
    }
    const std::string text = doc->journal().to_jsonl();
    const Journal parsed = Journal::from_jsonl(text);
    CHECK(parsed.base() == doc->journal().base());
    REQUIRE(parsed.entries().size() == doc->journal().entries().size());
    CHECK(parsed.to_jsonl() == text);

    auto fresh = Document::create_blank(test_tables(), 2, "JOURNAL");
    REQUIRE(fresh->state_hash() == parsed.base());
    std::string error;
    REQUIRE(replay(*fresh, parsed.entries(), &error));
    CHECK(fresh->state_hash() == doc->state_hash());
    CHECK(fresh->journal().to_jsonl() == text);
    CHECK(fresh->history().cursor() == doc->history().cursor());

    CHECK_THROWS_WITH(Journal::from_jsonl("{\"op\":\"undo\"}\n"), Catch::Matchers::ContainsSubstring("header"));
    CHECK_THROWS_WITH(Journal::from_jsonl(std::string(R"({"format":"openA4-editor-journal","version":1})") + "\n" +
                                          R"({"op":"cmd","cmd":"set_height","x":1,"bogus":2})" + "\n"),
                      Catch::Matchers::ContainsSubstring("unknown field"));
    Journal bad;
    bad.append({.op = JournalOp::commit, .label = {}, .command = {}});
    CHECK_FALSE(replay(*fresh, bad.entries(), &error));
    CHECK_THAT(error, Catch::Matchers::ContainsSubstring("commit without a transaction"));
}

TEST_CASE("editor: the blank template saves as a valid map set", "[editor]") {
    const fs::path dir = temp_dir("blank");
    auto doc = Document::create_blank(test_tables(), 7, "NEUSTADT");
    CHECK(doc->provenance().origin == Origin::blank);
    CHECK_FALSE(doc->provenance().derived_from_original());
    CHECK_FALSE(doc->dirty());  // untouched blank map is unmodified (#349)
    const fs::path folder = dir / "MAP07";
    REQUIRE(doc->save(folder).ok());
    CHECK_FALSE(doc->dirty());

    oa4::save::IoReport report;
    oa4::save::SaveSet set = oa4::save::SaveSet::read(folder, oa4::save::SetKind::detect, report);
    REQUIRE(report.ok());
    CHECK_FALSE(set.is_save());
    for (std::size_t i = 0; i < oa4::save::kMapFileCount; ++i) {
        const oa4::save::FileSpec& spec = oa4::save::file_specs()[i];
        INFO(spec.name);
        CHECK(fs::file_size(folder / std::string(spec.name)) == spec.size);
    }
    CHECK(fs::exists(folder / "MAP"));
    CHECK_FALSE(fs::exists(folder / "CI.DAT"));
    const oa4::save::AvImage av = set.av();
    CHECK(av.scenario() == 7);
    CHECK(av.name() == "NEUSTADT");
    // The shipped maps' layout words the original needs (DOSBox acceptance M9.13): zoom 1 (0 = divide by zero in
    // map_camera_clamp), the camera limits (0 = no top bar), palette bank 3, economy phase 1.
    const auto word = [&av](std::size_t off) { return av.raw[off] | (av.raw[off + 1] << 8U); };
    CHECK(word(0x0054) == 1);
    CHECK(word(0x0056) == 1);
    CHECK(word(0x00A0) == 32);
    CHECK(word(0x00A6) == 592);
    CHECK(word(0x003A) == 3);
    CHECK(word(0x0012) == 1);

    // Map layers: flat ground at level 3, the catalogue consistent (DC = recount, row 0 void, no track).
    tr::MapLayers m;
    REQUIRE(m.load_raw(set.file(SaveFile::mb), set.file(SaveFile::mr), set.file(SaveFile::mh), set.file(SaveFile::ma),
                       set.file(SaveFile::db), set.file(SaveFile::dr), set.file(SaveFile::dc)));
    const std::vector<std::uint16_t> dc = m.dc;
    m.recount();
    CHECK(m.dc == dc);
    CHECK(m.used_cell_types() == 1);
    CHECK(m.cell_type(10, 20) == 1);
    CHECK(m.cell_sprite(10, 20, 3) == 0x00);
    CHECK(m.cell_sprite(10, 20, 0) == 0x36);
    CHECK(m.track_sprite(10, 20, 3) == tr::kNoSprite);
    CHECK(m.ground_level(64, 64) == 3);

    // It reopens as the same state, still shareable, and the original's new-game step accepts it.
    auto again = Document::open(folder, test_tables(), report);
    CHECK(again->state_hash() == doc->state_hash());
    CHECK(again->provenance().origin == Origin::blank);
    const oa4::save::NewGameResult game = oa4::save::start_new_game(set, 7);
    CHECK(game.av.state.cash == 12'500'000);
    CHECK(game.av.state.year == 1);
    CHECK(game.av.state.month == 4);

    CHECK_THROWS_AS(Document::create_blank(test_tables(), 11), EditorError);
}

TEST_CASE("editor: transactions, refusals, free commands and the dirty flag", "[editor]") {
    const fs::path dir = temp_dir("txn");
    auto doc = Document::create_blank(test_tables(), 1);
    REQUIRE(doc->save(dir / "MAP01").ok());
    const std::string saved = doc->state_hash();

    // One transaction = one undo step.
    doc->begin("raise");
    for (int x = 10; x < 14; ++x) {
        REQUIRE(doc->execute(SetHeight{.x = x, .y = 10, .height = 16}).ok());
    }
    CHECK_FALSE(doc->undo());  // refused inside a transaction
    REQUIRE(doc->commit());
    CHECK(doc->history().steps().size() == 1);
    CHECK(doc->history().steps().back().commands.size() == 4);
    CHECK(doc->dirty());
    REQUIRE(doc->undo());
    CHECK(doc->state_hash() == saved);
    CHECK_FALSE(doc->dirty());  // back at the saved state
    REQUIRE(doc->redo());

    // Rollback discards the changes; a transaction without changes leaves no step.
    const std::string before = doc->state_hash();
    doc->begin("discard");
    REQUIRE(doc->execute(SetBuildingState{.x = 1, .y = 1, .value = 0x91}).ok());
    CHECK(doc->state_hash() != before);
    REQUIRE(doc->rollback());
    CHECK(doc->state_hash() == before);
    CHECK(doc->map().ma[tr::MapLayers::index(1, 1)] == 0);
    doc->begin("nothing");
    REQUIRE(doc->commit());
    CHECK(doc->history().steps().size() == 1);
    CHECK_FALSE(doc->commit());
    CHECK_FALSE(doc->rollback());

    // 63 is the highest height (MH bits 0..5).
    REQUIRE(doc->execute(SetHeight{.x = 2, .y = 2, .height = 63}).ok());
    CHECK(doc->map().mh[tr::MapLayers::index(2, 2)] == 63);

    // Refusals change nothing and leave no undo step.
    const std::size_t steps = doc->history().steps().size();
    const std::string h = doc->state_hash();
    CHECK(doc->execute(SetHeight{.x = 128, .y = 0, .height = 12}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetHeight{.x = 0, .y = 0, .height = 64}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetCellSprite{.x = 0, .y = 0, .level = 16, .sprite = 0}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetTrackSprite{.x = 0, .y = 0, .level = 12, .sprite = 0}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetMapName{.name = "SEVENTEEN CHARS!!"}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SimCommand{sc::SetSpeed{.speed = 10}}).refusal == Refusal::not_in_editor);
    CHECK(doc->execute(SimCommand{sc::SharesBuy{.company = 1, .quantity = 1}}).refusal == Refusal::not_in_editor);
    const Result sell = doc->execute(SimCommand{sc::VehicleSell{.slot = 3}});
    CHECK(sell.refusal == Refusal::sim_refused);
    CHECK(sell.sim.reason == sc::Reason::slot_empty);
    CHECK(doc->state_hash() == h);
    CHECK(doc->history().steps().size() == steps);

    // Sim commands run free: the vehicle is bought, no money moves.
    const std::int64_t cash = doc->av().state.cash;
    const Result buy = doc->execute(SimCommand{sc::VehicleBuy{.slot = 0, .model = 18, .cars = 3}});
    REQUIRE(buy.ok());
    CHECK(doc->network().vehicles[0].model == 18);
    CHECK(doc->av().state.cash == cash);
    const Result drag = doc->execute(
        SimCommand{sc::TrackDrag{.tool = 0, .remove = 0, .x = 40, .ys = 34, .view_level = 3, .dir = 5, .steps = 4}});
    REQUIRE(drag.ok());
    CHECK(doc->map().track_sprite(40, 40, 3) == 0x41);
    CHECK(doc->av().state.cash == cash);

    // Catalogue setter: painting reuses or allocates a DB row and keeps DC.
    const unsigned types = doc->map().used_cell_types();
    REQUIRE(doc->execute(SetCellSprite{.x = 50, .y = 50, .level = 4, .sprite = 0xB3}).ok());
    CHECK(doc->map().cell_sprite(50, 50, 4) == 0xB3);
    CHECK(doc->map().used_cell_types() == types + 1);
    REQUIRE(doc->execute(SetCellSprite{.x = 51, .y = 50, .level = 4, .sprite = 0xB3}).ok());
    CHECK(doc->map().cell_type(51, 50) == doc->map().cell_type(50, 50));  // the row is shared
    CHECK(doc->map().used_cell_types() == types + 1);

    REQUIRE(doc->execute(SetMapName{.name = "KLEINSTADT"}).ok());
    CHECK(doc->name() == "KLEINSTADT");

    // Map info is part of the dirty state and survives save/open; the crash info names the journal.
    REQUIRE(doc->save(dir / "MAP01").ok());
    oa4::save::Json info = oa4::save::Json::object();
    info.set("author", oa4::save::Json::string("tester"));
    doc->set_map_info(info);
    CHECK(doc->dirty());
    REQUIRE(doc->save(dir / "MAP01").ok());
    oa4::save::IoReport report;
    auto again = Document::open(dir / "MAP01", test_tables(), report);
    CHECK(again->map_info() == info);
    CHECK(again->name() == "KLEINSTADT");
    const auto crash = doc->crash_info();
    CHECK(crash.size() > 5);
    CHECK(crash.back().second.find("set_map_name") != std::string::npos);
}

TEST_CASE("editor: a cleared copy keeps the AV fields and the provenance", "[editor]") {
    const fs::path dir = temp_dir("copy");
    oa4::save::IoReport report;
    noise_set(false, 99).write(dir / "MAP05", oa4::save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    auto source = Document::open(dir / "MAP05", test_tables(), report);
    auto copy = Document::create_cleared_copy(*source);
    CHECK(copy->provenance().origin == Origin::cleared_copy);
    CHECK(copy->provenance().derived_from_original());
    CHECK(copy->provenance().base_sha256 == source->state_hash());
    CHECK(copy->name() == source->name());
    CHECK(copy->map().used_cell_types() == 1);
    CHECK(copy->network().vehicles[0].model == 0);
    const auto& av = copy->files()[static_cast<std::size_t>(SaveFile::av)];
    const auto& src_av = source->files()[static_cast<std::size_t>(SaveFile::av)];
    CHECK(std::equal(av.begin(), av.begin() + 0x0194, src_av.begin()));  // scenario fields kept
    CHECK(std::all_of(av.begin() + 0x0194, av.begin() + 0x0D94, [](std::uint8_t b) { return b == 0; }));

    auto blank = Document::create_blank(test_tables(), 4);
    CHECK(Document::create_cleared_copy(*blank)->provenance().origin == Origin::blank);
}

TEST_CASE("editor: autosave writes the folder and the journal when due", "[editor]") {
    const fs::path dir = temp_dir("autosave");
    const EditorDirs dirs = editor_dirs(dir);
    CHECK(dirs.autosave == dir / "editor" / "autosave");
    CHECK(dirs.maps == dir / "editor" / "maps");
    CHECK(folder_name("Berlin 2 (Süd)") == "berlin-2-s-d");
    CHECK(folder_name("  ") == "map");

    auto doc = Document::create_blank(test_tables(), 1, "AUTO");
    REQUIRE(doc->save(dir / "MAP01").ok());
    Autosaver saver(dirs.autosave, std::chrono::seconds(60));
    const auto t0 = Autosaver::Clock::time_point{} + std::chrono::hours(1);
    CHECK_FALSE(saver.maybe_save(*doc, t0));                             // starts the interval
    CHECK_FALSE(saver.maybe_save(*doc, t0 + std::chrono::seconds(70)));  // clean: nothing to save
    REQUIRE(doc->execute(SetHeight{.x = 3, .y = 2, .height = 13}).ok());
    CHECK(saver.maybe_save(*doc, t0 + std::chrono::seconds(80)));
    REQUIRE(doc->execute(SetHeight{.x = 3, .y = 3, .height = 14}).ok());
    CHECK_FALSE(saver.maybe_save(*doc, t0 + std::chrono::seconds(100)));  // dirty, but the interval runs
    CHECK(saver.maybe_save(*doc, t0 + std::chrono::seconds(150)));
    const fs::path folder = saver.folder_for(*doc);
    CHECK(folder == dirs.autosave / "auto");
    CHECK(fs::file_size(folder / "MH.DAT") == 16384);
    const std::string text = [&] {
        std::ifstream in(folder / std::string(kJournalFileName), std::ios::binary);
        std::ostringstream s;
        s << in.rdbuf();
        return s.str();
    }();
    const Journal j = Journal::from_jsonl(text);
    REQUIRE(j.entries().size() == 2);
    CHECK(to_string(j.entries()[1]) == "set_height x=3 y=3 height=14");
    CHECK_FALSE(saver.maybe_save(*doc, t0 + std::chrono::seconds(400)));  // same state as autosaved
}

TEST_CASE("editor: byte diffs and the history limits", "[editor]") {
    FileImage a;
    for (auto& f : a) {
        f.assign(64, 0);
    }
    FileImage b = a;
    b[0][3] = 1;
    b[0][5] = 2;   // joined with the run at 3 (gap 1 < 8)
    b[0][40] = 3;  // own run
    b[12][63] = 4;
    const auto d = diff(a, b);
    REQUIRE(d.size() == 2);
    REQUIRE(d[0].runs.size() == 2);
    CHECK(d[0].runs[0].offset == 3);
    CHECK(d[0].runs[0].after == std::vector<std::uint8_t>{1, 0, 2});
    CHECK(d[1].file == SaveFile::av);
    FileImage c = a;
    REQUIRE(apply(c, d, true));
    CHECK(c == b);
    REQUIRE(apply(c, d, false));
    CHECK(c == a);
    FileImage small = a;
    small[0].resize(10);
    CHECK_FALSE(apply(small, d, true));

    History h({.max_bytes = 1, .min_steps = 3});
    for (int i = 0; i < 5; ++i) {
        h.push(Step{.label = std::to_string(i), .commands = {}, .diffs = d});
    }
    CHECK(h.steps().size() == 3);
    CHECK(h.dropped() == 2);
    CHECK(h.steps().front().label == "2");
    CHECK(h.cursor() == 3);
}

TEST_CASE("map names are shown in UTF-8: the game's 'g' is an O umlaut (#239)", "[editor][document]") {
    auto doc = Document::create_blank(test_tables(), 2, "GgTEBORG");
    CHECK(doc->name() == "GgTEBORG");  // the game's encoding stays as stored
    CHECK(doc->display_name() == "G\xC3\x96TEBORG");
    // The validator names the original map the same way: reopen the saved folder as an original map.
    const std::filesystem::path dir = oa4::test::unique_root("oa4-editor-test") / "umlaut";
    std::filesystem::remove_all(dir);
    REQUIRE(doc->save(dir).ok());
    std::filesystem::remove(dir / std::string{oa4::save::kSidecarFileName});  // no sidecar = an original map
    oa4::save::IoReport io;
    auto reopened = Document::open(dir, test_tables(), io);
    bool seen = false;
    for (const auto& f : validate(*reopened)) {
        if (f.rule == "R-DERIVED-LOCAL") {
            seen = true;
            CHECK(f.message.find("GÖTEBORG") != std::string::npos);
            CHECK(f.message.find("GgTEBORG") == std::string::npos);
        }
    }
    CHECK(seen);
}
