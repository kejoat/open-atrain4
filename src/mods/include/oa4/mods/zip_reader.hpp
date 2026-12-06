#pragma once
// Safe read-only zip access for mod packages (design docs/design/mod-api.md section 8.1; libzip, D10). Every entry
// is checked before anything is read: path rules (check_package_path), no symlinks or other special files, only
// stored/deflate entries without encryption, limits on entry count, per-file and total size and the compression ratio
// (zip bombs). Reads are streamed in chunks and stop as soon as an entry produces more bytes than it declared or than
// the limits allow, so a lying header cannot exhaust memory. Nothing is ever extracted to disk.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct zip;  // libzip's zip_t, kept out of this header

namespace oa4::mods {

// Limits for one package (zip or folder). The defaults are the design values; tests pass smaller ones.
struct PackageLimits {
    std::size_t max_entries = 10'000;                     // files and folders
    std::uint64_t max_total_size = 512ULL * 1024 * 1024;  // uncompressed, all files
    std::uint64_t max_file_size = 128ULL * 1024 * 1024;   // uncompressed, one file
    std::uint64_t max_ratio = 100;                        // uncompressed : compressed, per entry and in total
    std::uint64_t ratio_min_size = 64ULL * 1024;          // entries smaller than this skip the ratio check
};

// One problem with a package: `file` is the path inside the package ("" = the package itself).
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct PackageError {
    std::string file{};
    std::string message{};
    // "maps/x/AV.DAT: is a copy of the original game file ..." or just the message.
    [[nodiscard]] std::string to_string() const;
};

struct ZipEntry {
    std::string name{};  // validated path, '/' separators, no trailing '/'
    std::uint64_t index = 0;
    std::uint64_t size = 0;             // declared uncompressed size
    std::uint64_t compressed_size = 0;  // declared compressed size
};
// NOLINTEND(readability-redundant-member-init)

// Checks a path inside a package (zip entry name or folder-relative path with '/' separators; folders without the
// trailing '/'). Returns the reason if it is not allowed: empty, longer than 255 characters, absolute, drive letter,
// backslash, control or non-ASCII characters, characters Windows cannot store (: * ? " < > |), empty, "." or ".."
// components, components ending in a dot or space, Windows device names (CON, NUL, COM1, ...).
[[nodiscard]] std::optional<std::string> check_package_path(std::string_view path);

// A path from a package as it may appear in messages and logs: bytes outside printable ASCII (and the backslash) as
// \xNN, cut after 255 characters with "...". Entry names are untrusted: control characters could forge log lines.
[[nodiscard]] std::string printable_path(std::string_view path);

// A package location on disk for messages and logs: its folder as the player configured it, its own name (zip file or
// folder name, chosen by the mod author) through printable_path.
[[nodiscard]] std::string printable_location(const std::filesystem::path& location);

// Whether a file of this path may be in a package (design 8.1 allowlist): json lua png wav flac ogg txt md, licence
// and readme files without extension, and the original map file names (AV.DAT, ...) inside maps/.
[[nodiscard]] bool is_allowed_file_type(std::string_view path);

// Adds an error for every path (file or folder, also implied parent folders) that differs from an earlier one only
// in letter case ("Maps/a.png" vs "maps/b.png"): such a package would unpack differently on Windows and Linux.
void check_case_collisions(std::span<const std::string> paths, std::vector<PackageError>& errors);

class ZipArchive {
public:
    // Sink for streamed reads; called with chunks of at most 64 KiB.
    using Sink = std::function<void(std::span<const std::uint8_t>)>;

    // Opens a zip file and checks its directory against all rules; nothing is unpacked. Every problem is added to
    // `errors` (entry name + reason). Entries with problems are left out of entries(); the archive stays open so the
    // valid ones (e.g. mod.json, to name the mod in messages) can still be read, but a package with errors must be
    // rejected. is_open() is false only when the file is not a readable zip or has too many entries.
    [[nodiscard]] static ZipArchive open_file(const std::filesystem::path& path, const PackageLimits& limits,
                                              std::vector<PackageError>& errors);
    // Same for a zip in memory (tests, fuzzing). `data` must outlive the archive.
    [[nodiscard]] static ZipArchive open_memory(std::span<const std::uint8_t> data, const PackageLimits& limits,
                                                std::vector<PackageError>& errors);

    ZipArchive() noexcept;
    ZipArchive(ZipArchive&& other) noexcept;
    ZipArchive& operator=(ZipArchive&& other) noexcept;
    ZipArchive(const ZipArchive&) = delete;
    ZipArchive& operator=(const ZipArchive&) = delete;
    ~ZipArchive();

    [[nodiscard]] bool is_open() const noexcept { return zip_ != nullptr; }
    // The regular files (folders are left out), sorted by name.
    [[nodiscard]] const std::vector<ZipEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] const ZipEntry* find(std::string_view name) const noexcept;

    // Streams one entry through `sink`. Returns the reason on failure: read/CRC error, or more or fewer bytes than
    // declared (the check runs per chunk, so a lying header never produces more than its declared size + one chunk).
    [[nodiscard]] std::optional<std::string> read(const ZipEntry& entry, const Sink& sink) const;
    // Reads a whole entry into memory (size already bounded by the limits at open time).
    [[nodiscard]] std::optional<std::string> read_all(const ZipEntry& entry, std::vector<std::uint8_t>& out) const;

private:
    struct Closer {
        void operator()(::zip* archive) const noexcept;
    };
    static ZipArchive open_checked(::zip* archive, std::uint64_t archive_size, const PackageLimits& limits,
                                   std::vector<PackageError>& errors);

    std::unique_ptr<::zip, Closer> zip_;
    std::vector<ZipEntry> entries_;
};

}  // namespace oa4::mods
