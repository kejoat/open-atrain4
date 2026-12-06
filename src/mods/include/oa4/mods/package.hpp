#pragma once
// Mod packages and the catalog of the per-user mods/ folder (design docs/design/mod-api.md section 8.1, ADR 0008,
// ADR 0012).
//
// A package is a folder or a .zip with mod.json at its root. Reading one checks every file against the zip/path rules
// (zip_reader.hpp), the limits, the file-type allowlist and the original-file guard, hashes every file and validates
// the manifest. Package identity (recorded in saves): SHA-256 over the files sorted by path, each contributing
// "<path>\0<sha256 hex>\n"; folder and zip with the same files have the same hash.
//
// Catalog: every folder and *.zip directly inside mods/ (names starting with '.' are skipped). When several valid
// packages have the same id, a folder wins over zips (development override, ADR 0008), otherwise the first by file
// name; the others are "shadowed" (WARN). Every rejected or shadowed package is logged at WARN in module "mods" with
// id, version, file and the exact reason (D5).

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "oa4/mods/manifest.hpp"
#include "oa4/mods/zip_reader.hpp"

namespace oa4::content {
class EditionDb;
}

namespace oa4::mods {

// Known files of the original game (data/editions/*.tsv): size + SHA-256. A mod file with the same content is
// rejected whatever its name (renaming does not make it the mod author's work, ADR 0009). Empty files and files of
// zero bytes only (up to 64 KiB, e.g. the MA.DAT of a map without office towers) are ignored: they carry no content.
class OriginalFiles {
public:
    // NOLINTBEGIN(readability-redundant-member-init)
    struct Match {
        std::string edition{};
        std::string path{};
    };
    // NOLINTEND(readability-redundant-member-init)

    [[nodiscard]] static OriginalFiles from(const content::EditionDb& db);
    void add(std::uint64_t size, std::string sha256, Match where);
    [[nodiscard]] const Match* find(std::uint64_t size, std::string_view sha256) const;
    [[nodiscard]] std::size_t size() const noexcept { return count_; }

private:
    // NOLINTBEGIN(readability-redundant-member-init)
    struct Known {
        std::string sha256{};
        Match where{};
    };
    // NOLINTEND(readability-redundant-member-init)
    std::unordered_map<std::uint64_t, std::vector<Known>> by_size_;
    std::size_t count_ = 0;
};

enum class PackageKind : std::uint8_t { folder, zip };

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct PackageFile {
    std::string path{};  // '/' separators, as in the package
    std::uint64_t size = 0;
    std::string sha256{};  // lower-case hex
};

struct PackageOptions {
    PackageLimits limits{};
    const OriginalFiles* originals = nullptr;  // nullptr = no original-file guard (tests only)
    // Set from another thread to stop reading a zip between its entries (the Mods window closes during an install);
    // the package then has the error "reading was cancelled".
    const std::atomic<bool>* cancel = nullptr;
};

struct Package {
    std::filesystem::path location{};
    PackageKind kind = PackageKind::folder;
    std::optional<ModManifest> manifest{};  // set when mod.json parsed and validated (even if other errors exist)
    std::vector<PackageFile> files{};       // sorted by path
    std::string hash{};                     // package identity; empty when the package could not be read
    std::vector<PackageError> errors{};     // empty = usable

    [[nodiscard]] bool ok() const noexcept { return errors.empty() && manifest.has_value(); }
    [[nodiscard]] const PackageFile* find(std::string_view path) const noexcept;
    // "'id' 1.2.0 (mods/foo.zip)" or "(mods/foo.zip)" without a manifest: how logs and the CLI name a package.
    [[nodiscard]] std::string label() const;
};

enum class PackageStatus : std::uint8_t {
    ok,        // usable; whether it loads is decided by the resolver
    rejected,  // errors (see Package::errors)
    shadowed,  // another package with the same id wins (folder over zip, else first by file name)
};

struct CatalogEntry {
    Package package{};
    PackageStatus status = PackageStatus::ok;
    std::string reason{};  // for rejected and shadowed
};

struct Catalog {
    std::filesystem::path dir{};
    std::vector<CatalogEntry> entries{};  // sorted by file name

    // The packages with status ok, sorted by id (ids are unique among them).
    [[nodiscard]] std::vector<const Package*> available() const;
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] std::string_view to_string(PackageStatus status) noexcept;

// The hash over (path, content hash) pairs; `files` must be sorted by path.
[[nodiscard]] std::string package_hash(std::span<const PackageFile> files);

// Reads a folder or .zip package (any other path is an error). Never throws for bad content; I/O problems become
// PackageErrors too. Does not log (the catalog and the CLI log with context).
[[nodiscard]] Package read_package(const std::filesystem::path& path, const PackageOptions& options);
// A zip in memory (tests, fuzzing); `label` is used as its location.
[[nodiscard]] Package read_zip_package(std::span<const std::uint8_t> data, const std::filesystem::path& label,
                                       const PackageOptions& options);

// Reads one file of a package that read_package accepted (for the virtual file system). The content must still match
// the recorded hash (the package may have changed on disk since). Returns the reason on failure.
[[nodiscard]] std::optional<std::string> read_package_file(const Package& package, std::string_view path,
                                                           std::vector<std::uint8_t>& out,
                                                           const PackageLimits& limits = {});

// Scans the mods folder (see the header comment). A missing folder gives an empty catalog (INFO).
[[nodiscard]] Catalog scan_mods_dir(const std::filesystem::path& dir, const PackageOptions& options);

// The catalog after an install without reading the folder again: the entries at `removed` are dropped, `added` (a
// package read_package accepted) replaces an entry at the same location or is inserted by file name, and the
// folder-over-zip / first-by-name rule is applied again.
void update_catalog(Catalog& catalog, std::span<const std::filesystem::path> removed, Package added);

}  // namespace oa4::mods
