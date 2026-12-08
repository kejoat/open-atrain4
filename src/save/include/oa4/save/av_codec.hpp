#pragma once
// AV.DAT: the serialized game variables (docs/spec/formats/saves.md section 4). The codec maps the variables the
// simulation models onto sim::GameState and carries every other byte of the file verbatim in `raw`, so an unmodified
// image encodes back to exactly the bytes it was decoded from (unused bytes, check value and random words included).

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "oa4/sim/game_state.hpp"

namespace oa4::save {

inline constexpr std::size_t kAvSize = 7168;

// Offsets of AV fields that callers and tests address directly (saves.md 4.2).
namespace av {
inline constexpr std::size_t scenario = 0x0000;        // u16: 1..10, != 0 marks a used slot
inline constexpr std::size_t lost_a = 0x0004;          // u16: saved but never restored by the original's load
inline constexpr std::size_t flags_a = 0x0014;         // u16: bit 0 year overflow, bits 1..15 majority holdings
inline constexpr std::size_t outside_holder = 0x0016;  // u16 (5c31:D728): outside holder of A-IV shares
inline constexpr std::size_t flags_b = 0x0018;         // u16: majority-holding flags 16..31
inline constexpr std::size_t lost_b = 0x001C;          // u16: saved but never restored
inline constexpr std::size_t lost_c = 0x001E;          // u16: saved but never restored
inline constexpr std::size_t name = 0x0020;            // 16 characters, space or NUL padded
inline constexpr std::size_t name_size = 16;
inline constexpr std::size_t check_value = 0x0046;         // i16, written by the original, never read
inline constexpr std::size_t random_a = 0x0048;            // u16 0..19, written, never read
inline constexpr std::size_t random_b = 0x004A;            // u16 0..99
inline constexpr std::size_t random_c = 0x0050;            // u16 0..1999
inline constexpr std::size_t counter_15fc = 0x0184;        // u16 (DS:15FC): decays by 3 monthly, cleared at new game
inline constexpr std::size_t population_history = 0x0E52;  // u16 x 18 (DS:1678): population, then 17 years back
inline constexpr std::size_t airport = 0x0E82;             // u16 (DS:16A0): 1 while an airport stands
inline constexpr std::size_t ports = 0x0E84;               // u16 (DS:16A2): number of ports
inline constexpr std::size_t ship_current = 0x19AC;        // i16 (6a1a:6440): ship record under way, 0..4
}  // namespace av

// Byte ranges [offset, offset + size) the original neither writes nor reads (saves.md 4.3).
struct ByteRange {
    std::size_t offset;
    std::size_t size;
};
[[nodiscard]] std::span<const ByteRange> av_unused_ranges() noexcept;
// The six bytes the original saves but never restores on load (saves.md 4.4).
[[nodiscard]] std::span<const ByteRange> av_lost_on_load_ranges() noexcept;

enum class AvWriteMode : std::uint8_t {
    // Round trip: bytes the codec does not model are written exactly as decoded (check value, random words and the
    // unused ranges included). Unmodified images reproduce the source file bit for bit.
    preserve,
    // New save: unused ranges are zeroed, the check value is recomputed, the random words are zero.
    canonical,
};

struct AvImage {
    sim::GameState state{};
    std::array<std::uint8_t, kAvSize> raw{};  // the file as read; unmodelled fields live only here

    [[nodiscard]] std::uint16_t word(std::size_t offset) const;
    void set_word(std::size_t offset, std::uint16_t value);
    [[nodiscard]] std::uint16_t scenario() const { return word(av::scenario); }
    // Map/company name without trailing spaces and NULs.
    [[nodiscard]] std::string name() const;
};

// Throws formats::FormatError unless exactly 7,168 bytes are given.
[[nodiscard]] AvImage decode_av(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::vector<std::uint8_t> encode_av(const AvImage& image, AvWriteMode mode);

// The original's check value (saves.md 4.5) for the image as it would be written: cash mod 10,000 (C remainder) plus
// the signed high bytes of AV 0x18 and 0x14, year mod 10, the word at 0x34 and the day, as i16. Informational.
[[nodiscard]] std::int16_t av_check_value(const AvImage& image) noexcept;

}  // namespace oa4::save
