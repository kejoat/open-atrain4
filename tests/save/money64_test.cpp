// 64-bit money in the save (issue #152, saves.md 14): AV.DAT holds the values clamped to the i32 range, the sidecar's
// "money64" object the full ones; a stale sidecar value (AV.DAT changed since) loses.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <limits>

#include "../test_tmp.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4;
using namespace oa4::save;
namespace fs = std::filesystem;

namespace {

constexpr std::int64_t kI32Max = std::numeric_limits<std::int32_t>::max();
constexpr std::int64_t kI32Min = std::numeric_limits<std::int32_t>::min();

std::int32_t av_long(const SaveSet& set, std::size_t off) {
    const auto& av = set.file(SaveFile::av);
    return static_cast<std::int32_t>(
        static_cast<std::uint32_t>(av[off]) | (static_cast<std::uint32_t>(av[off + 1]) << 8U) |
        (static_cast<std::uint32_t>(av[off + 2]) << 16U) | (static_cast<std::uint32_t>(av[off + 3]) << 24U));
}

SaveSet wide_set(std::int64_t cash) {
    SaveSet set(SetKind::save);
    AvImage image = set.av();
    image.state.cash = cash;
    image.state.min_cash = cash - 1;
    image.state.cash_hist[1][3] = cash / 2;
    image.state.aktiva[11] = cash + 100;
    image.state.capital[11] = -cash;  // below the i32 minimum
    image.state.profit = 42;          // fits: written as is
    set.set_av(image, AvWriteMode::canonical);
    return set;
}

}  // namespace

TEST_CASE("money64: AV.DAT gets the clamp, the sidecar the full values, a round trip restores them", "[save][cash64]") {
    constexpr std::int64_t kCash = 5'000'000'000'000;
    const SaveSet set = wide_set(kCash);
    // AV.DAT: 0x7FFFFFFF at most (never FF FF FF FF), INT32_MIN at least.
    CHECK(av_long(set, 0x13B4) == kI32Max);
    CHECK(av_long(set, 0x13B8) == kI32Max);
    CHECK(av_long(set, 0x13D0 + 0x14 * 11) == kI32Max);
    CHECK(av_long(set, 0x13D0 + 0x14 * 11 + 12) == kI32Min);
    CHECK(av_long(set, 0x1840) == 42);
    REQUIRE(set.has_sidecar());
    const Json* wide = set.sidecar_opt()->unknown.find(kMoney64Key);
    REQUIRE(wide != nullptr);
    CHECK(wide->find("cash")->as_int() == kCash);

    const fs::path dir = oa4::test::unique_root("oa4-money64-test") / "SAV01";
    IoReport wr;
    set.write(dir, WriteKind::save_folder, wr);
    REQUIRE(wr.ok());
    IoReport rr;
    const SaveSet back = SaveSet::read(dir, SetKind::detect, rr);
    const sim::GameState s = back.av().state;
    CHECK(s.cash == kCash);
    CHECK(s.min_cash == kCash - 1);
    CHECK(s.cash_hist[1][3] == kCash / 2);
    CHECK(s.aktiva[11] == kCash + 100);
    CHECK(s.capital[11] == -kCash);
    CHECK(s.profit == 42);
    // The plain AV decoder (and the original) sees the clamped values.
    CHECK(decode_av(back.file(SaveFile::av)).state.cash == kI32Max);
}

TEST_CASE("money64: no object while every value fits, removed when the values fit again", "[save][cash64]") {
    SaveSet set(SetKind::save);
    AvImage image = set.av();
    image.state.cash = kI32Max;  // the i32 maximum itself fits
    set.set_av(image, AvWriteMode::canonical);
    CHECK_FALSE(set.has_sidecar());  // a vanilla save gets no sidecar for this

    SaveSet wide = wide_set(kI32Max + 1);
    REQUIRE(wide.sidecar_opt()->unknown.find(kMoney64Key) != nullptr);
    AvImage small = wide.av();
    CHECK(small.state.cash == kI32Max + 1);
    small.state = sim::GameState{};
    wide.set_av(small, AvWriteMode::canonical);
    CHECK(wide.sidecar_opt()->unknown.find(kMoney64Key) == nullptr);
    CHECK(wide.av().state.cash == sim::GameState{}.cash);
}

TEST_CASE("money64: a value the original changed since keeps AV.DAT's; bad entries are skipped", "[save][cash64]") {
    sim::GameState s;
    s.cash = 1000;  // AV.DAT holds 1000, not the clamp of the sidecar's value
    s.min_cash = kI32Max;
    const Json json = Json::parse(R"({"cash": 9000000000000, "min_cash": 8000000000000, "aktiva": [1, 2],)"
                                  R"( "profit": "x", "capital": 5})");
    std::vector<std::string> problems;
    CHECK(apply_money64(json, s, &problems) == 1);
    CHECK(s.cash == 1000);
    CHECK(s.min_cash == 8'000'000'000'000);
    CHECK(problems.size() == 3);  // aktiva shape, profit kind, capital kind

    // Values beyond the practical maximum are bounded (an untrusted save cannot push cash near the i64 limit).
    sim::GameState t;
    t.cash = kI32Max;
    CHECK(apply_money64(Json::parse(R"({"cash": 9223372036854775807})"), t) == 1);
    CHECK(t.cash == sim::kCashMax64);
    CHECK(apply_money64(Json::parse("[]"), t, &problems) == 0);
}
