#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "oa4/formats/byte_source.hpp"
#include "oa4/world/game_tables.hpp"

namespace oa4::world {

// Reads the variant and map-view tables (GameTables::view) from the user's own `_.EXE`. The data segment (DGROUP)
// offsets of maps.md are converted to file offsets with the documented rule (DS offset X is at file offset X + 0x6A240:
// image offset = DS offset + 0x64440, file offset = image offset + 0x5E00). Only builds whose SHA-256 is known are
// accepted (German CD build, data/editions/de-cd.tsv); anything else, including an EXE changed by a4patch, throws
// formats::FormatError naming the hash found. `name` is used in messages.
[[nodiscard]] GameTables read_exe_tables(std::span<const std::uint8_t> exe, const std::string& name);
[[nodiscard]] GameTables read_exe_tables(const formats::ByteSource& exe);

// The one build whose table offsets are known: the unpatched German CD `_.EXE` (a hash is not game data; keep in sync
// with data/editions/de-cd.tsv). The other editions keep the tables at other offsets (docs/editions.md, issue #164).
inline constexpr std::uint64_t kSupportedExeSize = 463185;
inline constexpr std::string_view kSupportedExeSha256 =
    "1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd";
// True when `exe` is that build (size and SHA-256), i.e. read_exe_tables and the other readers of fixed EXE offsets
// (cursor, clock names, vehicle texts) can use it.
[[nodiscard]] bool is_supported_exe(std::span<const std::uint8_t> exe);

}  // namespace oa4::world
