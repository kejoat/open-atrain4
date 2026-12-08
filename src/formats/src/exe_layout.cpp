#include "oa4/formats/exe_layout.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "oa4/core/sha256.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::formats {
namespace {

// Offsets found by content alignment against the reference and checked at the code that addresses them (push /
// mov immediates of the same routines); docs/spec/formats/exe-layouts.md lists them with the evidence. The blocks
// cover every DGROUP range a reader uses (exe_tables.cpp windows, clock and name-template pointers).

// US CD "C.E.O." (and the same build installed with NETPLAY.EXE): DGROUP at file 0x6A270.
constexpr std::array<DsBlock, 7> kUsBlocks{{
    {.begin = 0x0000, .end = 0x0310, .delta = 0},
    {.begin = 0x0EE0, .end = 0x1F08, .delta = -4},
    {.begin = 0x32F0, .end = 0x33F4, .delta = -120},
    {.begin = 0x3410, .end = 0x3EE0, .delta = -132},
    {.begin = 0x4410, .end = 0x46E0, .delta = -202},
    {.begin = 0x47B0, .end = 0x4C10, .delta = -206},
    {.begin = 0x5420, .end = 0x57C8, .delta = -220},
}};
constexpr std::array<DsMove, 10> kUsTexts{{
    {.reference = 0x3222, .here = 0x31C6},  // Christmas greeting
    {.reference = 0x3259, .here = 0x31ED},  // New Year greeting
    {.reference = 0x52D3, .here = 0x5205},  // secretary's greeting after the first new game
    {.reference = 0x5884, .here = 0x57B2},  // takeover warning
    {.reference = 0x58BB, .here = 0x57EE},  // broker's takeover offer
    {.reference = 0x5922, .here = 0x5831},  // volume refusal
    {.reference = 0x5B86, .here = 0x5A98},  // cash milestone
    {.reference = 0x5BBC, .here = 0x5ACF},  // track milestone
    {.reference = 0x5C26, .here = 0x5B36},  // bank closed (another wording in this build)
    {.reference = 0x5C69, .here = 0x5B95},  // sixth loan refused
}};

// English floppy release (build A and v1.122 share the data segment): DGROUP at file 0x68BE0. The tables after
// 0x47B0 are ordered differently in this build, hence the many blocks.
constexpr std::array<DsBlock, 10> kFloppyBlocks{{
    {.begin = 0x0000, .end = 0x0310, .delta = 0},
    {.begin = 0x0EE0, .end = 0x1F08, .delta = 2},
    {.begin = 0x32F0, .end = 0x33F4, .delta = 16},
    {.begin = 0x3410, .end = 0x3EE0, .delta = 4},
    {.begin = 0x4410, .end = 0x46E0, .delta = 44},
    {.begin = 0x47B0, .end = 0x488E, .delta = 40},
    {.begin = 0x488E, .end = 0x4B04, .delta = 88},  // 0x4AB8..0x4B03 is not read (strings here)
    {.begin = 0x4B04, .end = 0x4B2E, .delta = 206},
    {.begin = 0x4B2E, .end = 0x4C10, .delta = 1206},
    {.begin = 0x5420, .end = 0x57C8, .delta = -2084},
}};
constexpr std::array<DsMove, 10> kFloppyTexts{{
    {.reference = 0x3222, .here = 0x320C},
    {.reference = 0x3259, .here = 0x3233},
    {.reference = 0x52D3, .here = 0x543E},
    {.reference = 0x5884, .here = 0x511A},
    {.reference = 0x58BB, .here = 0x5156},
    {.reference = 0x5922, .here = 0x5199},
    {.reference = 0x5B86, .here = 0x570C},
    {.reference = 0x5BBC, .here = 0x5743},
    {.reference = 0x5C26, .here = 0x51C8},
    {.reference = 0x5C69, .here = 0},  // no five-loan limit text in the floppy build
}};

// German floppy release v1.06: the English floppy's code and table order with German texts; DGROUP at file 0x68DE0
// (issue #302). The blocks are the English floppy's, each with its own shift (content alignment of every 8-byte run
// against both the reference and the English floppy, then the operands of the matched instructions).
constexpr std::array<DsBlock, 10> kGermanFloppyBlocks{{
    {.begin = 0x0000, .end = 0x0310, .delta = 0},
    {.begin = 0x0EE0, .end = 0x1F08, .delta = 6},
    {.begin = 0x32F0, .end = 0x33F4, .delta = 160},
    {.begin = 0x3410, .end = 0x3EE0, .delta = 160},
    {.begin = 0x4410, .end = 0x46E0, .delta = 260},
    {.begin = 0x47B0, .end = 0x488E, .delta = 260},
    {.begin = 0x488E, .end = 0x4B04, .delta = 296},
    {.begin = 0x4B04, .end = 0x4B2E, .delta = 404},
    {.begin = 0x4B2E, .end = 0x4C10, .delta = 1404},
    {.begin = 0x5420, .end = 0x57C8, .delta = -1886},
}};
constexpr std::array<DsMove, 10> kGermanFloppyTexts{{
    {.reference = 0x3222, .here = 0x327E},
    {.reference = 0x3259, .here = 0x32B5},
    {.reference = 0x52D3, .here = 0x5576},
    {.reference = 0x5884, .here = 0x51E0},
    {.reference = 0x58BB, .here = 0x5217},
    {.reference = 0x5922, .here = 0x527E},
    {.reference = 0x5B86, .here = 0x5852},
    {.reference = 0x5BBC, .here = 0x5888},
    {.reference = 0x5C26, .here = 0x52AC},
    {.reference = 0x5C69, .here = 0},  // no five-loan limit text, like the English floppy
}};
// The German floppy keeps the vehicle-text pointer tables where the reference has them.
constexpr std::array<DsMove, 7> kGermanPointerTables{{
    {.reference = 0x034E, .here = 0x034E},
    {.reference = 0x038C, .here = 0x038C},
    {.reference = 0x07C0, .here = 0x07C0},
    {.reference = 0x0A3C, .here = 0x0A3C},
    {.reference = 0x0BB8, .here = 0x0BB8},
    {.reference = 0x0BD4, .here = 0x0BD4},
    {.reference = 0x0DB2, .here = 0x0DB2},
}};

// Vehicle-text pointer tables, the same in both English builds.
constexpr std::array<DsMove, 7> kEnglishPointerTables{{
    {.reference = 0x034E, .here = 0x034E},  // vehicle states
    {.reference = 0x038C, .here = 0x038C},  // speed names
    {.reference = 0x07C0, .here = 0x07BA},  // type names
    {.reference = 0x0A3C, .here = 0x0A36},  // model names
    {.reference = 0x0BB8, .here = 0x0BB4},  // kind titles
    {.reference = 0x0BD4, .here = 0x0BD0},  // info labels
    {.reference = 0x0DB2, .here = 0x0DAE},  // stop column titles
}};

constexpr ExeLayout kGermanCd{.id = "de-cd", .name = "German CD", .ds_file = 0x6A240, .cursor_file = 0x26CF7};
constexpr ExeLayout kUsCd{.id = "us-cd",
                          .name = "US CD (C.E.O.)",
                          .ds_file = 0x6A270,
                          .cursor_file = 0x26CCF,
                          .blocks = kUsBlocks,
                          .texts = kUsTexts,
                          .pointer_tables = kEnglishPointerTables,
                          .english_date = true};
constexpr ExeLayout kEnglishFloppy{.id = "en-floppy",
                                   .name = "English floppy",
                                   .ds_file = 0x68BE0,
                                   .cursor_file = 0x27175,
                                   .blocks = kFloppyBlocks,
                                   .texts = kFloppyTexts,
                                   .pointer_tables = kEnglishPointerTables,
                                   .english_date = true};
constexpr ExeLayout kGermanFloppy{.id = "de-floppy",
                                  .name = "German floppy",
                                  .ds_file = 0x68DE0,
                                  .cursor_file = 0x27191,
                                  .blocks = kGermanFloppyBlocks,
                                  .texts = kGermanFloppyTexts,
                                  .pointer_tables = kGermanPointerTables};

// Keep in sync with data/editions/<edition>.tsv (exe-size, exe-sha256).
constexpr std::array<KnownExe, 6> kKnown{{
    {.edition = "de-cd",
     .size = 463185,
     .sha256 = "1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd",
     .layout = &kGermanCd},
    {.edition = "us-cd-ceo",
     .size = 463009,
     .sha256 = "3e4e4940a8de484980ac1d9563ebf0eef4d5e1752065ae32735a4f6d896aacdb",
     .layout = &kUsCd},
    {.edition = "us-ceo-netplay",
     .size = 463009,
     .sha256 = "b23029eafa9af1f88a773871a10ddf67b59d4f09c5a80d23f420f796a70b3a62",
     .layout = &kUsCd},
    {.edition = "en-floppy-a",
     .size = 455937,
     .sha256 = "2847dbfca9167ff27339bf242008693651e92b28ee30d578a18c47caff314ea4",
     .layout = &kEnglishFloppy},
    {.edition = "en-floppy-v1122",
     .size = 455937,
     .sha256 = "ea9e941b34c337b1090dfc01a46c5a60370501ca2a36b99940ca1b5caceb7e14",
     .layout = &kEnglishFloppy},
    {.edition = "de-floppy-v106",
     .size = 456779,
     .sha256 = "ca1d35a41695c19cf2da834bd3782a390dda1da128397f08d5692f4659c50658",
     .layout = &kGermanFloppy},
}};

std::optional<std::uint32_t> find_move(const ExeLayout& layout, std::span<const DsMove> moves,
                                       std::uint32_t ds) noexcept {
    if (layout.is_reference()) {
        return ds;
    }
    const auto it = std::ranges::find(moves, ds, &DsMove::reference);
    if (it == moves.end() || it->here == 0) {
        return std::nullopt;
    }
    return it->here;
}

}  // namespace

std::span<const KnownExe> known_exes() noexcept {
    return kKnown;
}

const ExeLayout& reference_exe_layout() noexcept {
    return kGermanCd;
}

const ExeLayout* find_exe_layout(std::uint64_t size, std::string_view sha256) noexcept {
    const auto it =
        std::ranges::find_if(kKnown, [&](const KnownExe& k) { return k.size == size && k.sha256 == sha256; });
    return it == kKnown.end() ? nullptr : it->layout;
}

const ExeLayout* find_exe_layout(std::span<const std::uint8_t> exe) {
    const bool size_known = std::ranges::any_of(kKnown, [&](const KnownExe& k) { return k.size == exe.size(); });
    return size_known ? find_exe_layout(exe.size(), sha256_hex(exe)) : nullptr;
}

std::optional<std::uint32_t> ExeDgroup::map(std::uint32_t ds) const noexcept {
    if (layout_->is_reference()) {
        return ds;
    }
    for (const DsBlock& b : layout_->blocks) {
        if (ds >= b.begin && ds < b.end) {
            return static_cast<std::uint32_t>(static_cast<std::int64_t>(ds) + b.delta);
        }
    }
    return std::nullopt;
}

std::size_t ExeDgroup::checked(std::size_t file, std::size_t count, std::uint32_t ds, const char* what) const {
    if (file > exe_.size() || count > exe_.size() - file) {
        throw FormatError(
            std::format("{} DS:{:#06x} of the {} build is at file offset {:#x} (+{}), outside the "
                        "{}-byte file",
                        what, ds, layout_->name, file, count, exe_.size()));
    }
    return file;
}

std::size_t ExeDgroup::at(std::uint32_t ds, std::size_t count) const {
    const std::optional<std::uint32_t> here = map(ds);
    // A range must not run into an unmapped offset or another block (the bytes would not belong together).
    const std::size_t n = std::max<std::size_t>(count, 1);
    const std::optional<std::uint32_t> last = map(ds + static_cast<std::uint32_t>(n) - 1);
    if (!here || !last || *last < *here || *last - *here != n - 1) {
        throw FormatError(
            std::format("reference DS:{:#06x} (+{}) is not mapped for the {} build", ds, count, layout_->name));
    }
    return checked(layout_->ds_file + *here, count, ds, "reference");
}

std::uint16_t ExeDgroup::u16(std::uint32_t ds) const {
    const std::size_t f = at(ds, 2);
    return static_cast<std::uint16_t>(exe_[f] | (exe_[f + 1] << 8U));
}

std::size_t ExeDgroup::own(std::uint32_t ds, std::size_t count) const {
    return checked(layout_->ds_file + ds, count, ds, "own");
}

std::size_t ExeDgroup::far(std::uint16_t seg, std::uint16_t off, std::size_t count) const {
    if (exe_.size() < 10) {
        throw FormatError(std::format("far address {:04X}:{:04X}: the file has only {} bytes", seg, off, exe_.size()));
    }
    const std::size_t header = static_cast<std::size_t>(exe_[8] | (exe_[9] << 8U)) * 16;
    return checked(header + std::size_t{seg} * 16 + off, count, off, "far");
}

std::optional<std::uint32_t> ExeDgroup::text(std::uint32_t ds) const noexcept {
    return find_move(*layout_, layout_->texts, ds);
}

std::optional<std::uint32_t> ExeDgroup::pointer_table(std::uint32_t ds) const noexcept {
    return find_move(*layout_, layout_->pointer_tables, ds);
}

}  // namespace oa4::formats
