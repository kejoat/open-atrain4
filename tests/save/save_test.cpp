#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../test_tmp.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/json.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/clock.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::save;
namespace fs = std::filesystem;
namespace sim = oa4::sim;

namespace {

// Deterministic pseudo-random bytes (xorshift), so every byte of a file differs.
std::vector<std::uint8_t> noise(std::size_t n, std::uint32_t seed) {
    std::vector<std::uint8_t> v(n);
    std::uint32_t x = seed * 2654435761U + 1U;
    for (auto& b : v) {
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        b = static_cast<std::uint8_t>(x >> 11U);
    }
    return v;
}

// A plausible AV.DAT: random bytes with a valid date so that load rules have something sensible to work on.
std::vector<std::uint8_t> sample_av(std::uint32_t seed = 7) {
    std::vector<std::uint8_t> av = noise(kAvSize, seed);
    AvImage img;
    std::copy(av.begin(), av.end(), img.raw.begin());
    img.set_word(av::scenario, 3);
    img.set_word(0x0006, 5);    // year
    img.set_word(0x0008, 6);    // month
    img.set_word(0x000A, 15);   // day
    img.set_word(0x000C, 5);    // hour
    img.set_word(0x000E, 247);  // tick
    img.set_word(0x0010, 2);    // weekday
    img.set_word(0x0012, 3);
    img.set_word(0x003C, 0);
    img.set_word(0x0036, 2);
    return {img.raw.begin(), img.raw.end()};
}

SaveSet sample_set(bool save, std::uint32_t seed = 1) {
    SaveSet set(save ? SetKind::save : SetKind::map);
    for (const FileSpec& spec : file_specs()) {
        set.file(spec.id) = noise(spec.size, seed + static_cast<std::uint32_t>(spec.id));
    }
    set.file(SaveFile::av) = sample_av(seed);
    return set;
}

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-save-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_file(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes chars
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void write_text(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

}  // namespace

TEST_CASE("json parses, keeps order and unknown content", "[save][json]") {
    const Json j = Json::parse(R"({"b": 1, "a": [true, null, "x\u00e4\n"], "n": 12345678901234, "f": 1.5e3})");
    REQUIRE(j.is_object());
    CHECK(j.keys() == std::vector<std::string>{"b", "a", "n", "f"});
    CHECK(j.find("b")->as_int() == 1);
    CHECK(j.find("n")->as_int() == 12345678901234);
    CHECK(j.find("a")->items()[2].as_string() == "x\xC3\xA4\n");
    CHECK(j.find("f")->as_int(-1) == -1);  // not a plain integer
    CHECK(Json::parse(j.dump()) == j);
    CHECK(Json::parse(j.dump(false)) == j);
    CHECK(j.dump(false).find("1.5e3") != std::string::npos);  // number text survives
}

TEST_CASE("json rejects malformed text with a position", "[save][json]") {
    CHECK_THROWS_WITH(Json::parse("{\"a\": }"), ContainsSubstring("JSON 1:7"));
    CHECK_THROWS_AS(Json::parse("[1,]"), oa4::formats::FormatError);
    CHECK_THROWS_AS(Json::parse("{} x"), oa4::formats::FormatError);
    CHECK_THROWS_AS(Json::parse("\"abc"), oa4::formats::FormatError);
    CHECK_THROWS_AS(Json::parse(std::string(100, '[')), oa4::formats::FormatError);
}

TEST_CASE("sidecar round trip keeps unknown keys", "[save][sidecar]") {
    const Sidecar s = Sidecar::from_json_text(
        R"({"format":"openA4-save","version":9,"release":"1.2","vanilla":false,"options":{"x":1},"mods":[{"id":"m"}],
            "future":{"deep":[1,2,3]},"other":"text"})");
    CHECK(s.version == 9);
    CHECK(s.newer_than_supported());
    CHECK_FALSE(s.vanilla);
    CHECK(s.unknown.keys() == std::vector<std::string>{"future", "other"});
    const Sidecar again = Sidecar::from_json_text(s.to_json_text());
    CHECK(again.unknown == s.unknown);
    CHECK(again.options == s.options);
    CHECK(again.mods == s.mods);
    CHECK_THROWS_AS(Sidecar::from_json_text("[1]"), oa4::formats::FormatError);
}

TEST_CASE("AV codec: unmodified image round-trips byte for byte", "[save][av]") {
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        const std::vector<std::uint8_t> bytes = noise(kAvSize, seed);
        const AvImage image = decode_av(bytes);
        CHECK(encode_av(image, AvWriteMode::preserve) == bytes);
    }
    CHECK_THROWS_WITH(decode_av(std::vector<std::uint8_t>(100)), ContainsSubstring("expected 7168 bytes, got 100"));
}

TEST_CASE("AV codec: a map saved in train sell mode starts with the 60 % vehicle valuation (#352)", "[save][av]") {
    // CD maps 8 and 10 ship word 0x130 (DS:0x1084) = 1: the new game values its vehicles at 60 % until a train buy.
    std::vector<std::uint8_t> bytes(kAvSize, 0);
    bytes[0x130] = 1;
    AvImage image = decode_av(bytes);
    CHECK(image.state.vehicle_value_discount);
    image.state.vehicle_value_discount = false;
    CHECK(encode_av(image, AvWriteMode::preserve)[0x130] == 0);
}

TEST_CASE("AV codec maps fields to the documented offsets", "[save][av]") {
    AvImage image = decode_av(std::vector<std::uint8_t>(kAvSize, 0));
    sim::GameState& s = image.state;
    s.year = 12;
    s.month = 4;
    s.day = 9;
    s.hour = 23;
    s.sub_tick = 311;
    s.weekday = 5;
    s.economy_phase = 4;
    s.cash = -123456;
    s.min_cash = 77;
    s.loan_slots[2].amount = 1000;
    s.loan_slots[2].due = sim::pack_date(3, 5, 7);
    s.loan_slots[2].rate = 9;
    s.share_price[35] = 999;
    s.share_price2[1] = 888;
    s.shares_held[7] = 4321;
    s.expense[1][2][3] = -5;  // k = 27, category 1
    s.income[2][0][0] = 42;   // k = 0, category 2
    s.aktiva[11] = 11;
    s.revenue_col[0] = 22;
    s.bank_rate = -3;
    s.year_overflow = true;
    s.tax_due = 555;
    s.land_sum = 66;
    s.population_history[0] = 2405;
    s.population_history[17] = 1234;
    const std::vector<std::uint8_t> out = encode_av(image, AvWriteMode::preserve);
    const auto w = [&](std::size_t o) { return static_cast<std::uint16_t>(out[o] | (out[o + 1] << 8U)); };
    const auto l = [&](std::size_t o) {
        return static_cast<std::int32_t>(w(o) | (static_cast<std::uint32_t>(w(o + 2)) << 16U));
    };
    CHECK(w(0x06) == 12);
    CHECK(w(0x08) == 4);
    CHECK(w(0x0A) == 9);
    CHECK(w(0x0C) == 23);
    CHECK(w(0x0E) == 311);
    CHECK(w(0x10) == 5);
    CHECK(w(0x12) == 4);
    CHECK(w(0x14) == 1);
    CHECK(l(0x13B4) == -123456);
    CHECK(l(0x13B8) == 77);
    CHECK(l(0x1858 + 16) == 1000);
    CHECK(l(0x185C + 16) == static_cast<std::int32_t>(sim::pack_date(3, 5, 7)));
    CHECK(w(0x12AA + 4) == 9);
    CHECK(w(0x0EA8 + 0x1A * 35) == 999);
    CHECK(w(0x0EAA + 0x1A) == 888);
    CHECK(w(0x1250 + 14) == 4321);
    CHECK(l(0x14C0 + 0x18 * 27 + 4) == -5);
    CHECK(l(0x14C0 + 0x14) == 42);
    CHECK(l(0x13D0 + 0x14 * 11) == 11);
    CHECK(l(0x13D0 + 0x10) == 22);
    CHECK(w(0x129E) == 0xFFFD);
    CHECK(l(0x1838) == 555);
    CHECK(l(0x0176) == 66);
    CHECK(w(0x0E52) == 2405);
    CHECK(w(0x0E52 + 34) == 1234);
    // Decoding what was written gives the same values back.
    const AvImage back = decode_av(out);
    CHECK(back.state.cash == -123456);
    CHECK(back.state.bank_rate == -3);
    CHECK(back.state.expense[1][2][3] == -5);
    CHECK(back.state.income[2][0][0] == 42);
    CHECK(back.state.loan_slots[2].due == sim::pack_date(3, 5, 7));
    CHECK(back.state.year_overflow);
}

TEST_CASE("AV codec keeps the other bits of the flag word and the high word of shares_total", "[save][av]") {
    std::vector<std::uint8_t> bytes(kAvSize, 0);
    bytes[0x14] = 0xFE;
    bytes[0x15] = 0xAB;  // majority flags + high byte (enters the check value)
    bytes[0x1856] = 0x34;
    bytes[0x1857] = 0x12;
    AvImage image = decode_av(bytes);
    CHECK_FALSE(image.state.year_overflow);
    image.state.year_overflow = true;
    image.state.shares_total = 9;
    const auto out = encode_av(image, AvWriteMode::preserve);
    CHECK(out[0x14] == 0xFF);
    CHECK(out[0x15] == 0xAB);
    CHECK(out[0x1854] == 9);
    CHECK(out[0x1856] == 0x34);
    CHECK(out[0x1857] == 0x12);
}

TEST_CASE("AV canonical mode zeroes unused bytes and computes the check value", "[save][av]") {
    std::vector<std::uint8_t> bytes = noise(kAvSize, 3);
    AvImage image = decode_av(bytes);
    image.state.cash = 12'345'678;
    image.state.year = 15;
    image.state.day = 28;
    image.set_word(0x0034, 7);
    image.raw[0x15] = 0xFF;  // signed -1
    image.raw[0x19] = 0x02;
    const auto out = encode_av(image, AvWriteMode::canonical);
    for (const ByteRange& r : av_unused_ranges()) {
        for (std::size_t i = 0; i < r.size; ++i) {
            REQUIRE(out[r.offset + i] == 0);
        }
    }
    std::size_t total = 0;
    for (const ByteRange& r : av_unused_ranges()) {
        total += r.size;
    }
    CHECK(total == 4 + 2 + 2 + 2 + 8 + 4 + 4 + 6 + 4 + 4 + 8 + 4 + 2 + 6 + 4 + 4 + 2 + 26 + 4 + 288);
    // 5678 + 2 (hi 0x19) - 1 (hi 0x15) + 5 (year mod 10) + 7 + 28 = 5719; the original's check value formula.
    const std::int16_t expected = 5678 + 2 - 1 + 5 + 7 + 28;
    CHECK(static_cast<std::int16_t>(out[0x46] | (out[0x47] << 8U)) == expected);
    // Negative cash keeps the sign of the C remainder.
    image.state.cash = -12'345'678;
    const auto neg = encode_av(image, AvWriteMode::canonical);
    CHECK(static_cast<std::int16_t>(neg[0x46] | (neg[0x47] << 8U)) ==
          static_cast<std::int16_t>(-5678 + 2 - 1 + 5 + 7 + 28));
    CHECK(av_check_value(image) == static_cast<std::int16_t>(-5678 + 2 - 1 + 5 + 7 + 28));
    // The modelled fields and the carried opaque bytes survive.
    const AvImage back = decode_av(out);
    CHECK(back.state.cash == 12'345'678);
    CHECK(out[0x0E3E] == bytes[0x0E3E]);
}

TEST_CASE("SaveSet: sizes and order of the 16 files", "[save][set]") {
    const auto specs = file_specs();
    std::size_t total = 0;
    for (const FileSpec& s : specs) {
        total += s.size;
    }
    CHECK(specs[0].name == "MB.DAT");
    CHECK(specs[12].name == "AV.DAT");
    CHECK(specs[15].name == "CJ.DAT");
    CHECK(file_spec(SaveFile::pb).size == 3450);
    CHECK(total ==
          16384 + 32768 + 16384 + 16384 + 3072 + 8192 + 12288 + 700 + 3450 + 3600 + 2080 + 3328 + 7168 + 3 * 149);
}

TEST_CASE("SaveSet: write and read back every file, marker and sidecar", "[save][set]") {
    const fs::path dir = temp_dir("oa4_save_set_rt");
    SaveSet set = sample_set(true);
    set.set_marker("SAV", {});
    set.sidecar().release = "test";
    set.sidecar().unknown.set("keep", Json::number(1));
    IoReport wr;
    set.write(dir / "SAV03", WriteKind::save_folder, wr);
    CHECK(wr.ok());
    CHECK(fs::file_size(dir / "SAV03" / "AT.DAT") == 3328);
    CHECK(fs::file_size(dir / "SAV03" / "SAV") == 0);

    IoReport rr;
    const SaveSet again = SaveSet::read(dir / "SAV03", SetKind::detect, rr);
    CHECK(rr.ok());
    CHECK(again.is_save());
    for (const FileSpec& spec : file_specs()) {
        CHECK(again.file(spec.id) == set.file(spec.id));
    }
    REQUIRE(again.marker_name());
    CHECK(*again.marker_name() == "SAV");
    REQUIRE(again.has_sidecar());
    CHECK(again.sidecar_opt()->release == "test");
    CHECK(again.sidecar_opt()->unknown.find("keep") != nullptr);
    fs::remove_all(dir);
}

TEST_CASE("SaveSet: a map has 13 files and ignores CI/CE/CJ", "[save][set]") {
    const fs::path dir = temp_dir("oa4_save_set_map");
    SaveSet map = sample_set(false);
    map.set_marker("MAP", {'a', 'b'});
    IoReport wr;
    map.write(dir / "MAP01", WriteKind::map_folder, wr);
    CHECK_FALSE(fs::exists(dir / "MAP01" / "CI.DAT"));
    CHECK(fs::exists(dir / "MAP01" / "AV.DAT"));
    write_file(dir / "MAP01" / "CJ.DAT", std::vector<std::uint8_t>(149, 0xFF));  // stray file: not read for a map
    IoReport rr;
    const SaveSet again = SaveSet::read(dir / "MAP01", SetKind::map, rr);
    CHECK(rr.ok());
    CHECK_FALSE(again.is_save());
    CHECK(again.file(SaveFile::cj) == std::vector<std::uint8_t>(149, 0));
    CHECK(again.marker_data() == std::vector<std::uint8_t>{'a', 'b'});
    // detect: folder name without CI/CE/CJ files is a map; the stray CJ makes it a save.
    CHECK(SaveSet::read(dir / "MAP01", SetKind::detect, rr).is_save());
    fs::remove(dir / "MAP01" / "CJ.DAT");
    CHECK_FALSE(SaveSet::read(dir / "MAP01", SetKind::detect, rr).is_save());
    fs::remove_all(dir);
}

TEST_CASE("SaveSet: a save written from a map is complete", "[save][set]") {
    const fs::path dir = temp_dir("oa4_save_set_map2save");
    SaveSet map = sample_set(false);
    map.set_marker("MAP", {'a'});
    for (auto& b : map.file(SaveFile::cj)) {
        b = 0xFF;  // stale buffer content: bit 7 must not leak into the save
    }
    for (auto& b : map.file(SaveFile::ci)) {
        b = 9;
    }
    IoReport wr;
    map.write(dir / "SAV01", WriteKind::save_folder, wr);
    CHECK(wr.ok());
    for (const FileSpec& spec : file_specs()) {
        CHECK(fs::exists(dir / "SAV01" / std::string(spec.name)));
    }
    CHECK(fs::file_size(dir / "SAV01" / "SAV") == 0);
    CHECK_FALSE(fs::exists(dir / "SAV01" / "MAP"));
    CHECK(read_file(dir / "SAV01" / "CI.DAT") == std::vector<std::uint8_t>(149, 0));
    CHECK(read_file(dir / "SAV01" / "CE.DAT") == std::vector<std::uint8_t>(149, 0));
    CHECK(read_file(dir / "SAV01" / "CJ.DAT") == std::vector<std::uint8_t>(149, 0x7F));
    IoReport rr;
    const SaveSet again = SaveSet::read(dir / "SAV01", SetKind::detect, rr);
    CHECK(rr.ok());
    CHECK(again.is_save());
    for (std::size_t i = 0; i < kMapFileCount; ++i) {
        CHECK(again.file(file_specs()[i].id) == map.file(file_specs()[i].id));
    }
    // A save written as a map folder has 13 files and no SAV marker.
    SaveSet save = sample_set(true);
    save.set_marker("SAV", {});
    save.write(dir / "MAP02", WriteKind::map_folder, wr);
    CHECK_FALSE(fs::exists(dir / "MAP02" / "CE.DAT"));
    CHECK_FALSE(fs::exists(dir / "MAP02" / "SAV"));
    fs::remove_all(dir);
}

TEST_CASE("SaveSet: short, long and missing files", "[save][set]") {
    const fs::path dir = temp_dir("oa4_save_set_bad");
    SaveSet set = sample_set(true);
    IoReport wr;
    set.write(dir, WriteKind::save_folder, wr);

    // Short MB.DAT: only the first 100 bytes overwrite the buffer.
    write_file(dir / "MB.DAT", std::vector<std::uint8_t>(100, 0xEE));
    // Long MH.DAT: extra bytes ignored.
    write_file(dir / "MH.DAT", std::vector<std::uint8_t>(16384 + 10, 0x11));
    // Missing MA.DAT: the old buffer content stays when reading into an existing set.
    fs::remove(dir / "MA.DAT");

    SaveSet target = sample_set(true, 50);
    const auto old_ma = target.file(SaveFile::ma);
    const auto old_mb = target.file(SaveFile::mb);
    IoReport rr;
    target.read_into(dir, SetKind::save, rr);
    REQUIRE(rr.issues.size() == 3);
    CHECK(rr.issues[0].kind == IssueKind::short_file);
    CHECK(rr.issues[0].file == "MB.DAT");
    CHECK(rr.issues[1].kind == IssueKind::long_file);
    CHECK(rr.issues[2].kind == IssueKind::missing);
    CHECK_FALSE(rr.original_failed);  // only the last file's open error is visible in the original
    CHECK(target.file(SaveFile::ma) == old_ma);
    CHECK(target.file(SaveFile::mb)[99] == 0xEE);
    CHECK(target.file(SaveFile::mb)[100] == old_mb[100]);
    CHECK(target.file(SaveFile::mb).size() == 16384);
    CHECK(target.file(SaveFile::mh).size() == 16384);
    CHECK(rr.summary().find("MB.DAT") != std::string::npos);

    // A missing last file (CJ for a save) is the one error the original notices; a missing AV is not for a save.
    fs::remove(dir / "CJ.DAT");
    fs::remove(dir / "AV.DAT");
    IoReport r2;
    static_cast<void>(SaveSet::read(dir, SetKind::save, r2));
    CHECK(r2.original_failed);
    IoReport r3;
    write_file(dir / "CJ.DAT", std::vector<std::uint8_t>(149, 0));
    static_cast<void>(SaveSet::read(dir, SetKind::save, r3));
    CHECK_FALSE(r3.original_failed);  // AV missing goes unnoticed (saves.md 2.2)
    CHECK(r3.issues.size() >= 2);
    IoReport r4;
    fs::remove(dir / "CJ.DAT");
    static_cast<void>(SaveSet::read(dir, SetKind::map, r4));  // for a map the last file is AV
    CHECK(r4.original_failed);

    CHECK_THROWS_WITH(SaveSet::read(dir / "nope", SetKind::map, r4), ContainsSubstring("does not exist"));
    fs::remove_all(dir);
}

TEST_CASE("SaveSet: events are reset on every load", "[save][set]") {
    const fs::path dir = temp_dir("oa4_save_set_events");
    SaveSet set(SetKind::map);
    IoReport wr;
    set.write(dir, WriteKind::map_folder, wr);
    SaveSet target = sample_set(true);
    for (auto& b : target.file(SaveFile::cj)) {
        b = 0xFF;
    }
    for (auto& b : target.file(SaveFile::ci)) {
        b = 9;
    }
    IoReport rr;
    target.read_into(dir, SetKind::map, rr);  // a map has no CE/CI/CJ files
    CHECK(target.file(SaveFile::ci) == std::vector<std::uint8_t>(149, 0));
    CHECK(target.file(SaveFile::ce) == std::vector<std::uint8_t>(149, 0));
    CHECK(target.file(SaveFile::cj) == std::vector<std::uint8_t>(149, 0x7F));  // bits 0..6 are constant data
    fs::remove_all(dir);
}

TEST_CASE("SaveSet: malformed and newer sidecar", "[save][set]") {
    const fs::path dir = temp_dir("oa4_save_set_sidecar");
    SaveSet set = sample_set(true);
    IoReport wr;
    set.write(dir, WriteKind::save_folder, wr);
    write_text(dir / "OPENA4.JSON", "{not json");
    IoReport rr;
    SaveSet a = SaveSet::read(dir, SetKind::save, rr);
    CHECK_FALSE(a.has_sidecar());
    REQUIRE(rr.issues.size() == 1);
    CHECK(rr.issues[0].kind == IssueKind::bad_sidecar);
    write_text(dir / "OPENA4.JSON", R"({"version": 99, "future": true})");
    SaveSet b = SaveSet::read(dir, SetKind::save, rr);
    REQUIRE(b.has_sidecar());
    REQUIRE(rr.issues.size() == 1);
    CHECK(rr.issues[0].kind == IssueKind::newer_sidecar);
    CHECK_FALSE(rr.original_failed);
    // Unknown keys survive a rewrite.
    IoReport w2;
    b.write(dir / "out", WriteKind::save_folder, w2);
    const SaveSet c = SaveSet::read(dir / "out", SetKind::save, rr);
    CHECK(c.sidecar_opt()->unknown.find("future") != nullptr);
    CHECK(c.sidecar_opt()->version == 99);
    fs::remove_all(dir);
}

TEST_CASE("SaveSet: network records map to sim state and back", "[save][set]") {
    SaveSet set(SetKind::save);
    auto& as = set.file(SaveFile::as);
    as[2 * 0x3C] = 5;
    as[2 * 0x3C + 3] = 0x40;
    as[2 * 0x3C + 0x3A] = 0x10;
    as[2 * 0x3C + 0x3B] = 0x01;
    set.file(SaveFile::sb)[0x34 * 3 + 3] = 7;
    set.file(SaveFile::at)[0x40 * 4 + 1] = 12;
    set.file(SaveFile::at)[0x40 * 4 + 0x17] = 3;
    sim::GameState state;
    set.read_network(state);
    CHECK(state.stations[2].active);
    CHECK_FALSE(state.stations[1].active);
    CHECK(state.stations[2].byte3 == 0x40);
    CHECK(state.stations[2].word3a == 0x0110);
    CHECK(state.bus_stops[3].byte3 == 7);
    CHECK(state.vehicle_records[4].model == 12);
    CHECK(state.vehicle_records[4].b == 3);
    const auto before = set.file(SaveFile::as);
    set.write_network(state);
    CHECK(set.file(SaveFile::as) == before);  // unchanged state changes no byte (name, counters stay)
    state.stations[2].word3a = 0x0220;
    state.stations[2].active = false;
    set.write_network(state);
    CHECK(set.file(SaveFile::as)[2 * 0x3C] == 0);
    CHECK(set.file(SaveFile::as)[2 * 0x3C + 0x3A] == 0x20);
}

TEST_CASE("SaveSet: transport network fills from the files and writes back identically", "[save][set]") {
    SaveSet set(SetKind::save);
    // Pseudo-random content in all five files so every byte of every record is covered.
    std::uint32_t seed = 12345;
    for (const SaveFile f : {SaveFile::at, SaveFile::as, SaveFile::sb, SaveFile::ap, SaveFile::pb}) {
        for (std::uint8_t& b : set.file(f)) {
            seed = seed * 1664525U + 1013904223U;
            b = static_cast<std::uint8_t>(seed >> 24U);
        }
    }
    set.file(SaveFile::at)[0x40 * 4 + 1] = 12;
    set.file(SaveFile::as)[0x3C * 2] = 5;
    sim::transport::Network network;
    REQUIRE(set.read_network(network));
    CHECK(network.vehicles[4].model == 12);
    CHECK(network.stations.active(2));
    CHECK(network.stations.raw()[0] == set.file(SaveFile::as)[0]);
    CHECK(network.pb[22] == set.file(SaveFile::pb)[22]);

    SaveSet copy = set;
    copy.write_network(network);
    for (const SaveFile f : {SaveFile::at, SaveFile::as, SaveFile::sb, SaveFile::ap, SaveFile::pb}) {
        CHECK(copy.file(f) == set.file(f));
    }
    network.vehicles[4].model = 20;
    network.bus_stops.set_byte(1, sim::transport::kStopX, 9);
    copy.write_network(network);
    CHECK(copy.file(SaveFile::at)[0x40 * 4 + 1] == 20);
    CHECK(copy.file(SaveFile::sb)[52] == 9);

    SaveSet bad = set;
    bad.file(SaveFile::ap).resize(10);
    sim::transport::Network untouched;
    CHECK_FALSE(bad.read_network(untouched));
}

TEST_CASE("load rules: next full hour, skipped jobs, lost bytes, tax quirk", "[save][load]") {
    AvImage image = decode_av(sample_av());
    image.set_word(av::lost_a, 0x1111);
    image.set_word(av::lost_b, 0x2222);
    image.set_word(av::lost_c, 0x3333);
    image.state.tax_due = 5000;
    image.state.land_row = 9;
    image.state.flag_bank_closed = true;
    int blocks = 0;
    int hourly = 0;
    class W final : public sim::World {
    public:
        int* hourly_calls = nullptr;
        void on_hour(sim::GameState& /*s*/) override { ++*hourly_calls; }
    } world;
    world.hourly_calls = &hourly;
    int after_hour = -1;
    apply_load_rules(
        image,
        {.rebuild_city_blocks = [&] { ++blocks; }, .after_load = [&](sim::GameState& s) { after_hour = s.hour; }}, true,
        world);
    CHECK(image.state.hour == 6);  // 05:247 becomes 06:00
    CHECK(after_hour == 6);        // the last step sees the loaded state
    CHECK(image.state.sub_tick == 0);
    CHECK(image.state.office_hours == 2);
    CHECK(hourly == 0);  // the hour's jobs do not run
    CHECK(blocks == 1);
    CHECK(image.state.tax_due == 0);  // June: outside April/May
    CHECK(image.state.land_row == 0);
    CHECK_FALSE(image.state.flag_bank_closed);
    CHECK(image.word(av::lost_a) == 0);
    CHECK(image.word(av::lost_b) == 0);
    CHECK(image.word(av::lost_c) == 0);
    CHECK(av_lost_on_load_ranges().size() == 3);

    // Midnight rolls the date, and in April the tax due is kept.
    AvImage late = decode_av(sample_av());
    late.state.year = 2;
    late.state.month = 4;
    late.state.day = 30;
    late.state.weekday = 6;
    late.state.hour = 23;
    late.state.sub_tick = 200;
    late.state.tax_due = 777;
    apply_load_rules(late, {}, false);
    CHECK(late.state.month == 5);
    CHECK(late.state.day == 1);
    CHECK(late.state.hour == 0);
    CHECK(late.state.weekday == 0);
    CHECK(late.state.tax_due == 777);
    CHECK(late.word(av::lost_a) == decode_av(sample_av()).word(av::lost_a));  // non-vanilla keeps the bytes
}

// economy.md 8, verified in DOSBox 2026-12-06: a save from 1 June 08:00 comes back at 09:00 tick 0 with due 0, so the
// skipped 09:00 job never charges the tax; the keep_tax_on_load fix pays it at load time instead.
TEST_CASE("load rules: a 1 June 08:00 save skips that year's tax", "[save][load]") {
    const auto june_save = [] {
        AvImage img = decode_av(sample_av());
        img.state.year = 1;
        img.state.month = 6;
        img.state.day = 1;
        img.state.hour = 8;
        img.state.sub_tick = 0;
        img.state.cash = 11'732'724;
        img.state.tax_due = 408'395;
        img.state.milestone_level = 1;
        return img;
    };
    int hourly = 0;
    class W final : public sim::World {
    public:
        int* hourly_calls = nullptr;
        void on_hour(sim::GameState& /*s*/) override { ++*hourly_calls; }
    } world;
    world.hourly_calls = &hourly;

    AvImage vanilla = june_save();
    apply_load_rules(vanilla, {}, true, world);
    CHECK(vanilla.state.hour == 9);
    CHECK(vanilla.state.sub_tick == 0);
    CHECK(hourly == 0);                       // the 09:00 jobs (tax call included) do not run
    CHECK(vanilla.state.tax_due == 0);        // and the June load clears the due
    CHECK(vanilla.state.cash == 11'732'724);  // nothing is charged

    sim::RuleOptions fixed;
    fixed.fix.keep_tax_on_load = true;
    AvImage kept = june_save();
    apply_load_rules(kept, {}, true, world, fixed);
    CHECK(kept.state.hour == 9);
    CHECK(kept.state.tax_due == 0);
    CHECK(kept.state.cash == 11'732'724 - 408'395);  // the skipped 09:00 tax is paid on load
    CHECK(kept.state.milestone_level == 1);          // cash was enough: no 0x10 marker

    AvImage early = june_save();  // 07:xx lands on 08:00: the fix keeps the due for the regular 09:00 call
    early.state.hour = 7;
    apply_load_rules(early, {}, true, world, fixed);
    CHECK(early.state.hour == 8);
    CHECK(early.state.tax_due == 408'395);
    CHECK(early.state.cash == 11'732'724);
}

TEST_CASE("new game from a map overrides the documented fields", "[save][newgame]") {
    SaveSet map = sample_set(false, 4);
    for (const SaveFile f : {SaveFile::as, SaveFile::sb, SaveFile::at}) {
        std::fill(map.file(f).begin(), map.file(f).end(), std::uint8_t{0});  // no upkeep in the daily run
    }
    // Give the map sane money values to divide.
    AvImage av = decode_av(std::vector<std::uint8_t>(kAvSize, 0));
    av.state.stammkapital = 4000;
    av.state.profit = 800;
    av.state.loans = 1200;
    av.state.loan_slots[0].amount = 800;
    av.state.loan_slots[1].amount = 400;
    av.state.cash = 999;
    av.state.year = 7;
    av.state.shares_held[0] = 1;
    av.state.shares_held[1] = 11;
    av.state.weekday = 4;  // the map's weekday, phase and A-IV price stand (economy.md 12 steps 1 and 5)
    av.state.economy_phase = 2;
    av.state.share_price[0] = 777;
    av.set_word(av::scenario, 0);
    av.set_word(av::outside_holder, 1);
    av.state.subsidiary_sales = 33;  // DS:0x15FC in the decoded state: the original clears it (step 5)
    for (std::size_t k = 0; k < av.state.population_history.size(); ++k) {
        av.state.population_history[k] = static_cast<std::uint16_t>(500 + k);
    }
    map.set_av(av, AvWriteMode::preserve);
    REQUIRE(map.av().state.subsidiary_sales == 33);
    for (auto& b : map.file(SaveFile::cj)) {
        b = 0xFF;
    }

    const NewGameResult r = start_new_game(map, 7);
    const AvImage out = map.av();
    CHECK(map.is_save());
    CHECK(out.scenario() == 7);
    CHECK(out.word(av::outside_holder) == 4000);
    CHECK(out.state.shares_held[0] == 2500);
    CHECK(out.state.shares_held[1] == 11);
    CHECK(out.state.cash > 12'000'000);  // 12.5 million plus the day's postings of the daily run
    CHECK(out.state.cash < 13'000'000);
    CHECK(out.state.year == 1);
    CHECK(out.state.month == 4);
    CHECK(out.state.day == 1);
    CHECK(out.state.hour == 0);
    CHECK(out.state.sub_tick == 0);
    CHECK(out.state.weekday == 4);
    CHECK(out.state.economy_phase == 2);
    CHECK(out.state.share_price[0] == 777);
    CHECK(out.word(av::counter_15fc) == 0);
    CHECK(out.state.subsidiary_sales == 0);
    CHECK(r.av.state.subsidiary_sales == 0);
    // 1 April at the new game: the statistics move one year back (no city here: index 0 stays the map's value).
    CHECK(out.state.population_history[0] == 500);
    CHECK(out.state.population_history[1] == 500);
    CHECK(out.state.population_history[2] == 501);
    CHECK(out.word(av::population_history + 2 * 17) == 516);
    CHECK(out.state.stammkapital == 1000);
    CHECK(out.state.loan_slots[0].amount == 200);
    CHECK(out.state.loan_slots[1].amount == 100);
    CHECK(out.state.sales_gain == 0);
    CHECK_FALSE(out.state.year_overflow);
    CHECK(map.file(SaveFile::cj) == std::vector<std::uint8_t>(149, 0x7F));  // events reset
    CHECK(map.file(SaveFile::ci) == std::vector<std::uint8_t>(149, 0));
    // Canonical write: unused bytes are zero and the check value is set.
    for (const ByteRange& range : av_unused_ranges()) {
        CHECK(map.file(SaveFile::av)[range.offset] == 0);
    }
    CHECK(static_cast<std::int16_t>(map.file(SaveFile::av)[0x46] | (map.file(SaveFile::av)[0x47] << 8U)) ==
          av_check_value(out));
    CHECK_FALSE(r.av.state.validate().has_value());

    CHECK_THROWS_WITH(start_new_game(map, 11), ContainsSubstring("scenario 11 outside 1..10"));
    CHECK_THROWS_AS(start_new_game(map, 0), oa4::formats::FormatError);
}

TEST_CASE("scenario tables and folder names", "[save][newgame]") {
    CHECK(scenario_share_count(1) == 6000);
    CHECK(scenario_share_count(10) == 500);
    CHECK(scenario_outside_holder(1) == 0);
    CHECK(scenario_outside_holder(2) == 2000);
    CHECK(scenario_outside_holder(3) == 3000);
    CHECK(scenario_outside_holder(4) == 2000);
    CHECK(scenario_outside_holder(5) == 4000);
    CHECK(scenario_outside_holder(10) == 4000);
    CHECK(scenario_from_folder_name("C:/x/MAP07") == 7);
    CHECK(scenario_from_folder_name("map10/") == 10);
    CHECK(scenario_from_folder_name("MAP") == 0);
}

// Optional check against real folders: A4_TEST_SAVES=<folder>;<folder>... (maps and saves of the original game).
// Every folder must load and write back byte-identical.
TEST_CASE("real map and save folders round-trip (A4_TEST_SAVES)", "[save][real]") {
    std::string folders;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, "A4_TEST_SAVES") == 0 && raw != nullptr) {
        folders = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv("A4_TEST_SAVES")) {  // NOLINT(concurrency-mt-unsafe)
        folders = v;
    }
#endif
    if (folders.empty()) {
        SKIP("A4_TEST_SAVES not set");
    }
    std::istringstream list(folders);
    std::string folder;
    while (std::getline(list, folder, ';')) {
        if (folder.empty()) {
            continue;
        }
        INFO(folder);
        IoReport rr;
        const SaveSet set = SaveSet::read(folder, SetKind::detect, rr);
        CHECK(rr.ok());
        SaveSet copy = set;
        copy.set_av(set.av(), AvWriteMode::preserve);
        for (const FileSpec& spec : file_specs()) {
            CHECK(copy.file(spec.id) == set.file(spec.id));
        }
        // Through the transport model: the five network files must come back byte-identical.
        sim::transport::Network network;
        CHECK(set.read_network(network));
        SaveSet via_network = set;
        via_network.write_network(network);
        for (const SaveFile f : {SaveFile::at, SaveFile::as, SaveFile::sb, SaveFile::ap, SaveFile::pb}) {
            CHECK(via_network.file(f) == set.file(f));
        }
        const fs::path out = temp_dir("oa4_save_real_rt");
        IoReport wr;
        copy.write(out, set.is_save() ? WriteKind::save_folder : WriteKind::map_folder, wr);
        CHECK(wr.ok());
        const std::size_t count = set.is_save() ? kFileCount : kMapFileCount;
        for (std::size_t i = 0; i < count; ++i) {
            const FileSpec& spec = file_specs()[i];
            CHECK(read_file(out / std::string(spec.name)) == set.file(spec.id));
        }
        fs::remove_all(out);
    }
}
