#include "oa4/world/exe_tables.hpp"

#include <sstream>
#include <string_view>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::world {
namespace {

using oa4::formats::FormatError;

template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

// Known build (a hash is not game data); keep in sync with data/editions/de-cd.tsv.
constexpr std::size_t kExeSize = 463185;
constexpr std::string_view kExeSha256 = "1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd";
constexpr std::size_t kDsToFile = 0x64440 + 0x5E00;  // DS offset -> file offset

// DGROUP offsets from maps.md. The mode table is indexed by id with base 0x35DC.
constexpr std::size_t kModeBase = 0x35DC;
constexpr std::size_t kFootprints = 0x3714;
constexpr std::size_t kPieces = 0x355C;
constexpr std::size_t kPiecesEnd = kFootprints;  // the piece words end where the footprint bytes begin

std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8U));
}

int nibble_size(unsigned v) noexcept {
    return v == 15 ? 16 : static_cast<int>(v);
}

}  // namespace

GameTables read_exe_tables(std::span<const std::uint8_t> exe, const std::string& name) {
    OA4_LOG_SCOPE("read_exe_tables", "file={} size={}", name, exe.size());
    if (exe.size() < 2 || exe[0] != 'M' || exe[1] != 'Z') {
        fail(name, ": not a DOS executable (no MZ signature)");
    }
    const std::string hash = sha256_hex(exe);
    if (exe.size() != kExeSize || hash != kExeSha256) {
        fail(name, ": unknown _.EXE build (size ", exe.size(), ", SHA-256 ", hash,
             "); the map tables are only known for the ", "unpatched German CD build (size ", kExeSize, ", SHA-256 ",
             kExeSha256, ")");
    }
    const auto at = [&](std::size_t ds) { return kDsToFile + ds; };

    GameTables t;
    for (std::size_t k = 0; k < kBuildingIdCount; ++k) {
        t.modes[k] = le16(exe, at(kModeBase + 2 * (kBuildingFirstId + k)));
        t.footprints[k] = exe[at(kFootprints + k)];
    }
    std::size_t words = 0;
    for (const std::uint8_t f : t.footprints) {
        words += static_cast<std::size_t>(nibble_size(f & 15U) * nibble_size(f >> 4U));
    }
    if (kPieces + 2 * words > kPiecesEnd) {
        fail(name, ": footprint table needs ", words, " piece words but only ", (kPiecesEnd - kPieces) / 2,
             " fit before the footprint table");
    }
    t.pieces.resize(words);
    for (std::size_t i = 0; i < words; ++i) {
        t.pieces[i] = le16(exe, at(kPieces + 2 * i));
    }
    return t;
}

GameTables read_exe_tables(const formats::ByteSource& exe) {
    return read_exe_tables(exe.read_vector(0, static_cast<std::size_t>(exe.size())), exe.name());
}

}  // namespace oa4::world
