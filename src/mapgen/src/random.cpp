#include "oa4/mapgen/random.hpp"

#include <bit>

namespace oa4::mapgen {

std::string_view stage_name(Stage s) noexcept {
    switch (s) {
        case Stage::blank:
            return "blank";
        case Stage::heights:
            return "heights";
        case Stage::water:
            return "water";
        case Stage::vegetation:
            return "vegetation";
        case Stage::towns:
            return "towns";
        case Stage::network:
            return "network";
        case Stage::scenario:
            return "scenario";
    }
    return "?";
}

std::uint64_t splitmix64_next(std::uint64_t& state) noexcept {
    state += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

std::uint64_t sub_seed(std::uint64_t seed, Stage stage, std::uint32_t attempt) noexcept {
    std::uint64_t state = seed;
    const std::uint64_t a = splitmix64_next(state);
    state = a ^ ((static_cast<std::uint64_t>(stage) << 32) | attempt);
    return splitmix64_next(state);
}

Rng::Rng(std::uint64_t seed) noexcept {
    std::uint64_t state = seed;
    for (auto& word : s_) {
        word = splitmix64_next(state);
    }
}

std::uint64_t Rng::next() noexcept {
    const std::uint64_t result = std::rotl(s_[1] * 5, 7) * 9;
    const std::uint64_t t = s_[1] << 17;
    s_[2] ^= s_[0];
    s_[3] ^= s_[1];
    s_[1] ^= s_[2];
    s_[0] ^= s_[3];
    s_[2] ^= t;
    s_[3] = std::rotl(s_[3], 45);
    return result;
}

std::uint64_t Rng::below(std::uint64_t bound) noexcept {
    if (bound == 0) {
        return 0;
    }
    // Rejection sampling: the first `threshold` values would make the low residues more likely.
    const std::uint64_t threshold = (0 - bound) % bound;
    for (;;) {
        const std::uint64_t r = next();
        if (r >= threshold) {
            return r % bound;
        }
    }
}

std::int64_t Rng::range(std::int64_t lo, std::int64_t hi) noexcept {
    if (hi <= lo) {
        return lo;
    }
    const auto span = static_cast<std::uint64_t>(hi) - static_cast<std::uint64_t>(lo) + 1;
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(lo) + below(span));  // span 0 = full range: below(0)=0
}

bool Rng::chance(std::uint32_t numerator, std::uint32_t denominator) noexcept {
    return denominator != 0 && below(denominator) < numerator;
}

}  // namespace oa4::mapgen
