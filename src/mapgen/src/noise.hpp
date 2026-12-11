#pragma once
// Integer-only value noise shared by the generator stages (fixed point: the same bits on every platform).

#include <algorithm>
#include <cstdint>

#include "oa4/mapgen/random.hpp"

namespace oa4::mapgen::noise {

inline std::int64_t lattice(std::uint64_t seed, std::int64_t ix, std::int64_t iy) noexcept {
    std::uint64_t s = seed ^ (static_cast<std::uint64_t>(ix) * std::uint64_t{0x9E3779B97F4A7C15}) ^
                      (static_cast<std::uint64_t>(iy) * std::uint64_t{0xC2B2AE3D27D4EB4F});
    return static_cast<std::int64_t>(splitmix64_next(s) >> 54);  // 0..1023
}

// Positions are in 1/16 cell units (>= 0), `period` in cells. Result 0..1023.
inline std::int64_t value_noise(std::uint64_t seed, std::int64_t px, std::int64_t py, std::int64_t period) noexcept {
    const std::int64_t size = period * 16;
    const std::int64_t ix = px / size;
    const std::int64_t iy = py / size;
    const auto smooth = [](std::int64_t t) { return t * t * (3 * 1024 - 2 * t) / (1024 * 1024); };  // t, result 0..1024
    const std::int64_t fx = smooth((px % size) * 1024 / size);
    const std::int64_t fy = smooth((py % size) * 1024 / size);
    const std::int64_t a = lattice(seed, ix, iy);
    const std::int64_t b = lattice(seed, ix + 1, iy);
    const std::int64_t c = lattice(seed, ix, iy + 1);
    const std::int64_t d = lattice(seed, ix + 1, iy + 1);
    const std::int64_t top = a + (b - a) * fx / 1024;
    const std::int64_t bottom = c + (d - c) * fx / 1024;
    return top + (bottom - top) * fy / 1024;
}

// Fractal sum: every octave halves the period (min 2 cells) and the weight. Result 0..1023.
// gain_shift 2 = gain 1/4 (smooth), 1 = gain 1/2 (rugged: hills and ragged forest edges).
inline std::int64_t fbm(std::uint64_t seed, std::int64_t px, std::int64_t py, std::int64_t period, int octaves,
                        int gain_shift = 2) noexcept {
    std::int64_t sum = 0;
    std::int64_t weights = 0;
    for (int i = 0; i < octaves; ++i) {
        const std::int64_t w = 1024 >> (gain_shift * i);
        sum += value_noise(seed + static_cast<std::uint64_t>(i) * std::uint64_t{0x1000193}, px, py,
                           std::max<std::int64_t>(4, period >> i)) *
               w;
        weights += w;
    }
    return sum / weights;
}

}  // namespace oa4::mapgen::noise
