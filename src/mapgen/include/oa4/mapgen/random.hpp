#pragma once
// Deterministic random numbers of the map generator (design 8). Own algorithms (splitmix64, xoshiro256**) because
// the standard distributions differ between standard libraries; the same seed must give the same map everywhere.
// Every stage draws from its own sub-seed, so changing one stage never reshuffles the others.

#include <array>
#include <cstdint>
#include <string_view>

namespace oa4::mapgen {

// Generator stages in pipeline order (design 4). The numeric value is part of the sub-seed: never renumber, only
// append.
enum class Stage : std::uint32_t {
    blank = 1,
    heights = 2,
    water = 3,
    vegetation = 4,
    towns = 5,
    network = 6,
    scenario = 7,
};
[[nodiscard]] std::string_view stage_name(Stage s) noexcept;

// One step of splitmix64 (state advances by the golden gamma); also the seed expander of Rng.
[[nodiscard]] std::uint64_t splitmix64_next(std::uint64_t& state) noexcept;

// hash(seed, stage, attempt): the seed of one stage. `attempt` is 0 for the first try; a failed quality check retries
// with attempt + 1 (design 2).
[[nodiscard]] std::uint64_t sub_seed(std::uint64_t seed, Stage stage, std::uint32_t attempt = 0) noexcept;

// xoshiro256** with integer-only helpers.
class Rng {
public:
    explicit Rng(std::uint64_t seed) noexcept;
    [[nodiscard]] std::uint64_t next() noexcept;
    // Uniform in [0, bound) without modulo bias; bound 0 returns 0.
    [[nodiscard]] std::uint64_t below(std::uint64_t bound) noexcept;
    // Uniform in [lo, hi] (inclusive); hi < lo returns lo.
    [[nodiscard]] std::int64_t range(std::int64_t lo, std::int64_t hi) noexcept;
    // True with probability numerator / denominator.
    [[nodiscard]] bool chance(std::uint32_t numerator, std::uint32_t denominator) noexcept;

private:
    std::array<std::uint64_t, 4> s_{};
};

}  // namespace oa4::mapgen
