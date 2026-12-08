#pragma once
// Where the game's tables, texts and cursor lie in each known build of the original `_.EXE` (issue #174,
// docs/spec/formats/exe-layouts.md). The readers (world::read_exe_tables, ui::read_cursor_from_exe,
// ui::read_clock_names_from_exe, app::read_vehicle_texts_from_exe) address everything by the DGROUP offsets of the
// reference build (German CD, ADR 0011); an ExeLayout maps those offsets to the build at hand. Only offsets and hashes
// live here, never game data (ADR 0009).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace oa4::formats {

// Reference DGROUP offsets [begin, end) lie at begin + delta in this build.
struct DsBlock {
    std::uint16_t begin = 0;
    std::uint16_t end = 0;
    std::int16_t delta = 0;
};

// A table or text the code addresses as a whole: reference DGROUP offset -> this build's offset (0 = not present).
struct DsMove {
    std::uint16_t reference = 0;
    std::uint16_t here = 0;
};

struct ExeLayout {
    std::string_view id;          // layout id: "de-cd", "us-cd", "en-floppy", "de-floppy"
    std::string_view name;        // for messages
    std::size_t ds_file = 0;      // file offset of DGROUP offset 0
    std::size_t cursor_file = 0;  // file offset of the cursor image (ui.md 4.1)
    // Empty blocks mark the reference itself: every offset, text and table stays where it is.
    std::span<const DsBlock> blocks{};
    std::span<const DsMove> texts{};           // own message texts
    std::span<const DsMove> pointer_tables{};  // far-pointer tables of the vehicle texts
    bool english_date = false;                 // the top bar draws YEAR y MON d (WDAY) (English builds, #280)
    [[nodiscard]] bool is_reference() const noexcept { return blocks.empty(); }
};

// A build of `_.EXE` OpenA4 can read, identified by size and SHA-256 (hashes are not game data).
struct KnownExe {
    std::string_view edition;  // edition id of data/editions/<id>.tsv
    std::uint64_t size = 0;
    std::string_view sha256;
    const ExeLayout* layout = nullptr;
};

[[nodiscard]] std::span<const KnownExe> known_exes() noexcept;
// The German CD build: the offsets the specs and the readers are written in.
[[nodiscard]] const ExeLayout& reference_exe_layout() noexcept;
// Layout of the build with this size and hash; nullptr for any other file (other editions, patched EXEs).
[[nodiscard]] const ExeLayout* find_exe_layout(std::uint64_t size, std::string_view sha256) noexcept;
[[nodiscard]] const ExeLayout* find_exe_layout(std::span<const std::uint8_t> exe);

// Reads a build through its layout with reference DGROUP offsets. Every access is bounds-checked and throws
// FormatError naming the offset, the build and the file size.
class ExeDgroup {
public:
    ExeDgroup(std::span<const std::uint8_t> exe, const ExeLayout& layout) noexcept : exe_(exe), layout_(&layout) {}

    [[nodiscard]] const ExeLayout& layout() const noexcept { return *layout_; }
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return exe_; }
    // This build's DGROUP offset of reference offset `ds`; nullopt when the layout does not map it.
    [[nodiscard]] std::optional<std::uint32_t> map(std::uint32_t ds) const noexcept;
    // File offset of reference offset `ds` (`count` bytes must fit); throws when unmapped or outside the file.
    [[nodiscard]] std::size_t at(std::uint32_t ds, std::size_t count = 1) const;
    [[nodiscard]] std::uint8_t u8(std::uint32_t ds) const { return exe_[at(ds)]; }
    [[nodiscard]] std::uint16_t u16(std::uint32_t ds) const;
    // File offset of this build's own DGROUP offset `ds` (a pointer value read from the file).
    [[nodiscard]] std::size_t own(std::uint32_t ds, std::size_t count = 1) const;
    // File offset of the far address seg:off of this build (load image after the MZ header).
    [[nodiscard]] std::size_t far(std::uint16_t seg, std::uint16_t off, std::size_t count = 1) const;
    // This build's offset of an own text / a vehicle-text pointer table; nullopt when the build has none.
    [[nodiscard]] std::optional<std::uint32_t> text(std::uint32_t ds) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> pointer_table(std::uint32_t ds) const noexcept;

private:
    [[nodiscard]] std::size_t checked(std::size_t file, std::size_t count, std::uint32_t ds, const char* what) const;

    std::span<const std::uint8_t> exe_;
    const ExeLayout* layout_;
};

}  // namespace oa4::formats
