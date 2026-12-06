#pragma once
// The online mod index (design docs/design/mod-index.md section 3): a static, signed index.json that lists mods with
// their versions, package URL, SHA-256 and size. This header is the data model, the strict parser/validator, the
// writer (openA4-cli mod index build) and the URL rules. It does no I/O; signatures are in minisign.hpp, fetching,
// caching and installing in index_client.hpp.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/mods/manifest.hpp"
#include "oa4/mods/semver.hpp"

namespace oa4::mods {

inline constexpr int kIndexFormat = 1;
inline constexpr std::size_t kMaxIndexBytes = std::size_t{4} * 1024 * 1024;
inline constexpr std::size_t kMaxIndexMods = 5000;
inline constexpr std::size_t kMaxIndexVersions = 100;
inline constexpr std::size_t kMaxIndexUrlChars = 2048;
// A package from the index is at most as large as a package may be uncompressed (PackageLimits::max_total_size).
inline constexpr std::uint64_t kMaxIndexPackageBytes = 512ULL * 1024 * 1024;
// JSON integers the index uses (sequence, times) stay exact in every JSON implementation.
inline constexpr std::int64_t kMaxIndexInteger = (std::int64_t{1} << 53) - 1;
// Freeze protection (design 5.2): every index expires, at most this long after it was generated.
inline constexpr std::int64_t kMaxIndexLifetimeSeconds = std::int64_t{366} * 86'400;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct IndexVersion {
    Semver version{};
    std::string url{};     // as written in the index (relative, https:// or file://)
    std::string sha256{};  // of the package file, lower-case hex
    std::uint64_t size = 0;
    VersionRange game{};         // OpenA4 versions that can load it (the manifest's "game")
    std::string package_hash{};  // optional package identity hash (packages.md "Package hash")
};

struct IndexMod {
    std::string id{};
    LocalizedText name{};
    LocalizedText description{};
    std::vector<std::string> authors{};
    std::string license{};
    std::string homepage{};
    std::vector<IndexVersion> versions{};  // newest first (sorted by the parser)
};

struct ModIndex {
    int format = kIndexFormat;
    std::string name{};
    std::int64_t sequence = 0;
    std::int64_t generated = 0;    // Unix time, seconds
    std::int64_t expires = 0;      // Unix time, seconds; required, generated < expires <= generated + 366 d
    std::vector<IndexMod> mods{};  // in file order; ids unique

    [[nodiscard]] const IndexMod* find(std::string_view id) const noexcept;
};

struct IndexParseResult {
    std::optional<ModIndex> index{};    // set exactly when errors is empty
    std::vector<std::string> errors{};  // "/mods/3/versions/0/sha256: ... is not ..."; at most 50
    [[nodiscard]] bool ok() const noexcept { return errors.empty(); }
};
// NOLINTEND(readability-redundant-member-init)

// Parses and validates index.json (only after its signature was checked, see index_client.hpp). Never throws for bad
// input; unknown properties are errors.
[[nodiscard]] IndexParseResult parse_mod_index(std::string_view text);

// Pretty-printed index.json (LF line ends) that parse_mod_index accepts again.
[[nodiscard]] std::string write_mod_index(const ModIndex& index);

// The newest version whose `game` range contains `game_version`, or nullptr.
[[nodiscard]] const IndexVersion* newest_compatible(const IndexMod& mod, const Semver& game_version) noexcept;

// Where a package listed in an index lives (section 3 "url"): a relative path is resolved against the index URL;
// https:// is always allowed, file:// only when the index itself is a file:// URL. nullopt with `error` otherwise.
[[nodiscard]] std::optional<std::string> resolve_package_url(std::string_view index_url, std::string_view url,
                                                             std::string& error);

// file:///C:/x/index.json (Windows) or file:///home/x/index.json -> local path; host empty or "localhost";
// percent-escapes decoded. nullopt with `error` for anything else.
[[nodiscard]] std::optional<std::filesystem::path> file_url_to_path(std::string_view url, std::string& error);
// The file:// URL of an absolute local path (unreserved characters kept, everything else percent-encoded).
[[nodiscard]] std::string path_to_file_url(const std::filesystem::path& path);

// The last segment of a URL ("index.json" of ".../mods/index.json"); the signature's trusted comment must name it.
[[nodiscard]] std::string url_file_name(std::string_view url);

}  // namespace oa4::mods
