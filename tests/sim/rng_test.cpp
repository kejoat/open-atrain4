#include "oa4/sim/rng.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>

using oa4::sim::Rng;
using oa4::sim::TermSource;

TEST_CASE("rand() is the Microsoft C generator with seed 1", "[sim][rng]") {
    Rng rng;
    // Well-known MS C sequence: state = state * 214013 + 2531011, result (state >> 16) & 0x7FFF.
    constexpr std::array<int, 5> kExpected{41, 18467, 6334, 26500, 19169};
    for (const int v : kExpected) {
        CHECK(rng.rand() == v);
    }
    CHECK(rng.state() != 1U);
}

TEST_CASE("random_range follows the original's signed 16-bit formula", "[sim][rng]") {
    SECTION("first draw: r = 41, counter 0, term 0 -> 1 + 41 % 99") {
        Rng rng;
        CHECK(rng.random_range(1, 100, 0) == 42);
    }
    SECTION("the game-clock term is added before the modulo") {
        Rng rng;
        CHECK(rng.random_range(1, 100, 100) == 43);  // (41 + 100) % 99 = 42
    }
    SECTION("second draw uses r % 100 = 67") {
        Rng rng;
        (void)rng.random_range(0, 10, 0);
        // r = 18467 -> 67, + term 3 = 70, 70 % 10 = 0
        CHECK(rng.random_range(0, 10, 3) == 0);
    }
    SECTION("negative action counter: remainder keeps the dividend's sign, then abs") {
        Rng rng;
        rng.set_action_counter(-150);  // -150 % 100 = -50; 41 - 50 = -9 -> |-9| = 9
        CHECK(rng.random_range(0, 10, 0) == 9);
    }
    SECTION("hi <= lo returns lo but still consumes one rand() step") {
        Rng rng;
        CHECK(rng.random_range(7, 7, 0) == 7);
        CHECK(rng.random_range(9, 3, 0) == 9);
        Rng other;
        (void)other.rand();
        (void)other.rand();
        CHECK(rng.state() == other.state());
    }
    SECTION("-32768 edge case: |v| stays negative and the result can fall below lo") {
        Rng rng;
        // 41 + 32727 = 32768 -> wraps to -32768; -32768 % 99 = -98 -> 1 - 98
        CHECK(rng.random_range(1, 100, 32727) == -97);
    }
    SECTION("the term wraps in 16 bits") {
        Rng a;
        Rng b;
        CHECK(a.random_range(0, 50, 7) == b.random_range(0, 50, static_cast<std::uint16_t>(7 + 65536 * 3)));
    }
}

TEST_CASE("game clock term and action counter", "[sim][rng]") {
    CHECK(Rng::game_clock_term(0, 0) == 0);
    CHECK(Rng::game_clock_term(1, 5) == 317);
    CHECK(Rng::game_clock_term(23, 311) == 7487);
    Rng rng;
    rng.set_action_counter(32767);
    rng.note_action();
    CHECK(rng.action_counter() == -32768);  // wraps like the original's i16
}

TEST_CASE("same seed and term give the same stream; real-time mode stays in range", "[sim][rng]") {
    Rng a(12345);
    Rng b(12345);
    for (int i = 0; i < 100; ++i) {
        const auto t = static_cast<std::uint16_t>(i * 37);
        CHECK(a.random_range(0, 1000, t) == b.random_range(0, 1000, t));
    }
    Rng real(1, TermSource::real_time);
    for (int i = 0; i < 100; ++i) {
        const std::int16_t v = real.random_range(10, 20, 0);
        CHECK(v >= 10);
        CHECK(v < 20);
    }
}

TEST_CASE("nominal clock: 72.8 BIOS ticks per game day from the session's game ticks", "[sim][rng]") {
    constexpr std::uint64_t kDay = 7488;
    CHECK(Rng::nominal_clock_term(0) == 0);
    CHECK(Rng::nominal_clock_term(719) == 6);
    CHECK(Rng::nominal_clock_term(720) == 7);
    CHECK(Rng::nominal_clock_term(kDay) == 72);
    CHECK(Rng::nominal_clock_term(10 * kDay) == 728);
    // The 16-bit term enters its upper (mirrored) half after ~450 game days and wraps after ~900.
    CHECK(Rng::nominal_clock_term(450 * kDay) == 32760);
    CHECK(Rng::nominal_clock_term(451 * kDay) > 32767);
    CHECK(Rng::nominal_clock_term(720ULL * 65536) == 0);  // 7 x 65,536 BIOS ticks

    Rng nominal(1, TermSource::nominal_clock);
    Rng reference;
    nominal.set_session_ticks(kDay);
    CHECK(nominal.term(1248) == 72);  // the game-clock argument is ignored
    CHECK(reference.term(1248) == 1248);
    CHECK(nominal.random_range(0, 1000, 1248) == reference.random_range(0, 1000, 72));
    nominal.advance_session_tick();
    CHECK(nominal.session_ticks() == kDay + 1);
}

// The daily stock price noise rr(0, B/10) - B/20 (city-and-market.md 4.3): with the game clock every 04:00 draw of a
// company lands in the same 199-wide window (T = 1248 each day), a fixed drift; with the nominal clock the window moves
// with T and the noise averages out over a year. Synthetic B/10 values 120..2920, ~1000 other draws per day.
TEST_CASE("daily price noise: zero mean over a year with the nominal clock, fixed drift with the game clock",
          "[sim][rng][stock]") {
    constexpr std::size_t kCompanies = 36;
    constexpr int kDays = 365;
    struct Stats {
        double mean_abs_bias = 0;
        double max_abs_bias = 0;
        double min_coverage = 1;
    };
    const auto run = [](TermSource source) {
        Rng rng(1, source);
        std::array<double, kCompanies> sum{};
        std::array<int, kCompanies> lo{};
        std::array<int, kCompanies> hi{};
        lo.fill(1 << 20);
        hi.fill(-1);
        const auto range = [](std::size_t i) { return 120 + (80 * static_cast<int>(i)); };
        for (int day = 0; day < kDays; ++day) {
            rng.set_session_ticks((static_cast<std::uint64_t>(day) * 7488) + 1248);  // 04:00
            for (std::size_t i = 0; i < kCompanies; ++i) {
                const int v = rng.random_range(0, static_cast<std::int16_t>(range(i)), Rng::game_clock_term(4, 0));
                sum[i] += v;
                lo[i] = std::min(lo[i], v);
                hi[i] = std::max(hi[i], v);
            }
            for (int k = 0; k < 1000; ++k) {
                (void)rng.rand();
            }
        }
        Stats st;
        for (std::size_t i = 0; i < kCompanies; ++i) {
            const double bias = (sum[i] / kDays / range(i)) - 0.5;  // mean noise in units of B/10
            st.mean_abs_bias += std::abs(bias) / static_cast<double>(kCompanies);
            st.max_abs_bias = std::max(st.max_abs_bias, std::abs(bias));
            st.min_coverage = std::min(st.min_coverage, static_cast<double>(hi[i] - lo[i]) / range(i));
        }
        return st;
    };
    const Stats nominal = run(TermSource::nominal_clock);
    INFO("nominal: mean |bias| " << nominal.mean_abs_bias << " max " << nominal.max_abs_bias << " min coverage "
                                 << nominal.min_coverage);
    CHECK(nominal.mean_abs_bias < 0.02);
    CHECK(nominal.max_abs_bias < 0.06);
    CHECK(nominal.min_coverage > 0.9);
    const Stats game = run(TermSource::game_clock);
    INFO("game clock: mean |bias| " << game.mean_abs_bias << " max " << game.max_abs_bias << " min coverage "
                                    << game.min_coverage);
    CHECK(game.mean_abs_bias > 0.1);
    CHECK(game.max_abs_bias > 0.3);
    CHECK(game.min_coverage < 0.1);
}
