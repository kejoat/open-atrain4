#pragma once

#include <cstdint>
#include <span>
#include <string>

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

}  // namespace oa4::world
