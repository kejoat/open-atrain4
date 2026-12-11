// Modern save slots (#260, #263): the atomic folder write, the rotating autosave slots, the slot metadata and the
// thumbnail. Synthetic folders only; the game-level flows (F5 / F9, the lists) are in app_test.cpp.
#include "oa4/app/save_store.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/formats/png.hpp"

namespace fs = std::filesystem;
namespace app = oa4::app;
namespace save = oa4::save;

namespace {

fs::path scratch(const char* name) {
    const fs::path dir = oa4::test::unique_root(name);
    fs::create_directories(dir);
    return dir;
}

std::string read_all(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write_all(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// A SlotMeta with only a label (designated initializers would trip GCC's -Wmissing-field-initializers).
app::SlotMeta named(std::string label) {
    app::SlotMeta meta;
    meta.label = std::move(label);
    return meta;
}

// A writer that puts one file AV.DAT with `content` into the folder it gets.
auto writer(std::string content, bool ok = true) {
    return [content = std::move(content), ok](const fs::path& folder) {
        save::IoReport report;
        write_all(folder / "AV.DAT", content);
        if (!ok) {
            report.issues.push_back({.file = "AV.DAT", .kind = save::IssueKind::unreadable, .message = "disk full"});
            report.original_failed = true;
        }
        return report;
    };
}

}  // namespace

TEST_CASE("save store: metadata round-trips and bad text reads as empty", "[app][saves]") {
    const app::SlotMeta meta{.label = "MY SAVE",
                             .map_name = "COMO",
                             .company_value = 123'456'789,
                             .saved_at = "2026-12-08T10:30:00Z",
                             .sequence = 7};
    const auto back = app::slot_meta_from_json(app::slot_meta_to_json(meta));
    REQUIRE(back.has_value());
    CHECK(*back == meta);
    CHECK_FALSE(app::slot_meta_from_json("[1, 2]").has_value());
    CHECK_FALSE(app::slot_meta_from_json("not json").has_value());
    const auto sparse = app::slot_meta_from_json(R"({"label": 5, "sequence": -3})");
    REQUIRE(sparse.has_value());
    CHECK(sparse->label.empty());
    CHECK(sparse->sequence == 0);
}

TEST_CASE("save store: an atomic write replaces the folder as a whole", "[app][saves]") {
    const fs::path dir = scratch("store-atomic");
    const fs::path slot = dir / "SAV11";
    std::string error;
    REQUIRE(app::write_slot_atomic(slot, writer("one"), named("A"), {}, &error));
    CHECK(read_all(slot / "AV.DAT") == "one");
    CHECK(app::read_slot_meta(slot)->label == "A");
    CHECK_FALSE(fs::exists(dir / "SAV11.new"));

    // A second save replaces the first completely: a file only the old folder had is gone.
    write_all(slot / "OLD.TXT", "x");
    const std::vector<std::uint8_t> thumb{1, 2, 3};
    REQUIRE(app::write_slot_atomic(slot, writer("two"), named("B"), thumb, &error));
    CHECK(read_all(slot / "AV.DAT") == "two");
    CHECK_FALSE(fs::exists(slot / "OLD.TXT"));
    CHECK(fs::exists(slot / std::string(app::kSlotThumbFile)));
    CHECK(app::read_slot_meta(slot)->label == "B");
    CHECK_FALSE(fs::exists(dir / "SAV11.old"));
    CHECK_FALSE(fs::exists(dir / "SAV11.new"));
}

TEST_CASE("save store: a failed write leaves the old save and no leftovers", "[app][saves]") {
    const fs::path dir = scratch("store-fail");
    const fs::path slot = dir / "SAV12";
    std::string error;
    REQUIRE(app::write_slot_atomic(slot, writer("good"), named("KEEP"), {}, &error));
    CHECK_FALSE(app::write_slot_atomic(slot, writer("bad", false), named("LOST"), {}, &error));
    CHECK_FALSE(error.empty());
    CHECK(read_all(slot / "AV.DAT") == "good");
    CHECK(app::read_slot_meta(slot)->label == "KEEP");
    CHECK_FALSE(fs::exists(dir / "SAV12.new"));
    CHECK_FALSE(fs::exists(dir / "SAV12.old"));
}

TEST_CASE("save store: recover_slot undoes a write that stopped between its renames", "[app][saves]") {
    const fs::path dir = scratch("store-recover");
    write_all(dir / "SAV13.old" / "AV.DAT", "previous");
    write_all(dir / "SAV13.new" / "AV.DAT", "half");
    CHECK(app::recover_slot(dir / "SAV13"));
    CHECK(read_all(dir / "SAV13" / "AV.DAT") == "previous");
    CHECK_FALSE(fs::exists(dir / "SAV13.new"));
    CHECK_FALSE(app::recover_slot(dir / "SAV13"));  // nothing left to repair
}

TEST_CASE("save store: autosaves rotate through their own slots", "[app][saves]") {
    const fs::path root = scratch("store-rotate");
    const app::UserDirs dirs = app::user_dirs_at(root);
    std::vector<unsigned> order;
    for (int i = 0; i < 7; ++i) {
        const app::AutosaveTarget t = app::next_autosave(dirs);
        order.push_back(t.index);
        app::SlotMeta meta;
        meta.sequence = t.sequence;
        std::string error;
        REQUIRE(app::write_slot_atomic(dirs.autosave_folder(t.index), writer(std::to_string(i)), meta, {}, &error));
    }
    // The empty slots first, then always the oldest one.
    CHECK(order == std::vector<unsigned>{1, 2, 3, 1, 2, 3, 1});
    CHECK(read_all(dirs.autosave_folder(1) / "AV.DAT") == "6");
    CHECK(read_all(dirs.autosave_folder(2) / "AV.DAT") == "4");
    CHECK(read_all(dirs.autosave_folder(3) / "AV.DAT") == "5");
    CHECK(app::next_autosave(dirs).index == 2);
    // None of them is a player's slot, and the quick save has its own folder.
    CHECK_FALSE(fs::exists(dirs.slot_folder(1)));
    CHECK(app::slot_path(dirs, {app::SlotKind::quick, 1}) == dirs.saves / "QUICK");
    CHECK(app::slot_path(dirs, {app::SlotKind::autosave, 2}) == dirs.saves / "AUTO02");
    CHECK(app::slot_path(dirs, {app::SlotKind::player, 25}) == dirs.saves / "SAV25");
}

TEST_CASE("save store: which months start an autosave", "[app][saves]") {
    using M = app::AutosaveMode;
    for (unsigned month = 1; month <= 12; ++month) {
        CHECK_FALSE(app::autosave_due(M::off, month));
        CHECK(app::autosave_due(M::monthly, month));
        CHECK(app::autosave_due(M::quarterly, month) == (month == 1 || month == 4 || month == 7 || month == 10));
    }
}

TEST_CASE("save store: the thumbnail is a 64 x 60 picture that reads back", "[app][saves]") {
    oa4::formats::Palette palette;
    palette.colors[1] = {200, 10, 10};
    palette.colors[2] = {10, 200, 10};
    const std::vector<std::uint8_t> png =
        app::make_thumbnail_png([](int x, int /*y*/) { return static_cast<std::uint8_t>(x < 64 ? 1 : 2); }, palette);
    REQUIRE_FALSE(png.empty());
    const fs::path dir = scratch("store-thumb");
    write_all(dir / std::string(app::kSlotThumbFile), std::string(png.begin(), png.end()));
    const app::ThumbRgb small = app::read_thumbnail(dir, 24, 16);
    REQUIRE(small.rgb.size() == 24 * 16 * 3);
    CHECK(small.rgb[0] == 200);             // left half red
    CHECK(small.rgb[(23) * 3 + 1] == 200);  // right half green
    CHECK(app::read_thumbnail(dir / "none", 24, 16).rgb.empty());
    write_all(dir / std::string(app::kSlotThumbFile), "damaged");
    CHECK(app::read_thumbnail(dir, 24, 16).rgb.empty());
}

TEST_CASE("save store: an own map's 256 x 256 preview is shrunk by averaging (#431)", "[app][saves]") {
    std::vector<std::uint8_t> rgba(256 * 256 * 4, 255);
    for (std::size_t y = 0; y < 256; ++y) {
        for (std::size_t x = 0; x < 256; ++x) {
            const std::size_t i = (y * 256 + x) * 4;
            rgba[i] = x < 128 ? 200 : 0;  // left half red, right half black
            rgba[i + 1] = 0;
            rgba[i + 2] = 0;
        }
    }
    const fs::path dir = scratch("store-map-thumb");
    const std::vector<std::uint8_t> png = oa4::formats::encode_png_rgba(256, 256, rgba);
    write_all(dir / std::string(app::kSlotThumbFile), std::string(png.begin(), png.end()));
    const app::ThumbRgb t = app::read_map_thumbnail(dir, 16, 16);
    REQUIRE(t.rgb.size() == 16 * 16 * 3);
    CHECK(t.rgb[0] == 200);
    CHECK(t.rgb[15 * 3] == 0);
    CHECK(app::read_map_thumbnail(dir / "none", 16, 16).rgb.empty());
    // A 64 x 60 save thumbnail is not a map preview.
    const std::vector<std::uint8_t> small =
        oa4::formats::encode_png_rgba(64, 60, std::vector<std::uint8_t>(64 * 60 * 4, 255));
    write_all(dir / std::string(app::kSlotThumbFile), std::string(small.begin(), small.end()));
    CHECK(app::read_map_thumbnail(dir, 16, 16).rgb.empty());
}

TEST_CASE("save store: compact money for the lists", "[app][saves]") {
    CHECK(app::compact_money(0) == "0");
    CHECK(app::compact_money(500) == "5000");  // 5,000 DM
    CHECK(app::compact_money(2'000) == "20K");
    CHECK(app::compact_money(130'000) == "1.3M");  // 1.3 million DM
    CHECK(app::compact_money(-130'000) == "-1.3M");
    CHECK(app::compact_money(2'000'000'000) == "20.0B");
    CHECK(app::compact_money(100).size() <= 7);
}
