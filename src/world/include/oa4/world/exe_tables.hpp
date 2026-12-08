#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "oa4/formats/byte_source.hpp"
#include "oa4/world/game_tables.hpp"

namespace oa4::world {

// Reads the variant and map-view tables (GameTables::view) and the other DGROUP tables from the user's own `_.EXE`.
// The DGROUP offsets of the specs (German CD, the reference build) are mapped to the build at hand with its
// formats::ExeLayout (issue #174: German CD, US CD, English floppy); for the reference, DS offset X is at file offset
// X + 0x6A240. Any other file, including an EXE changed by a4patch, throws formats::FormatError naming the hash found
// and the known builds. `name` is used in messages.
[[nodiscard]] GameTables read_exe_tables(std::span<const std::uint8_t> exe, const std::string& name);
[[nodiscard]] GameTables read_exe_tables(const formats::ByteSource& exe);

// The reference build: the unpatched German CD `_.EXE` (a hash is not game data; keep in sync with
// data/editions/de-cd.tsv and formats::known_exes()).
inline constexpr std::uint64_t kSupportedExeSize = 463185;
inline constexpr std::string_view kSupportedExeSha256 =
    "1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd";
// True when `exe` is a build whose layout is known (formats::find_exe_layout), i.e. read_exe_tables and the other
// readers of EXE offsets (cursor, clock names, vehicle texts) can use it.
[[nodiscard]] bool is_supported_exe(std::span<const std::uint8_t> exe);

}  // namespace oa4::world
