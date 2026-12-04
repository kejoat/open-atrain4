#include "oa4/sim/rng.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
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
