#pragma once
// mod.json: typed manifest, parser and validator (design docs/design/mod-api.md section 8.3; the published schema is
// data/schema/mod.schema.json). The validator is written by hand and checks exactly the rules of that schema, plus a
// few cross-field rules the schema cannot express (marked "semantic" in docs/modding/manifest.md). It collects all
// errors; each names the JSON pointer and the offending value.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/mods/semver.hpp"

namespace oa4::mods {

inline constexpr int kManifestFormat = 1;
inline constexpr std::size_t kMaxManifestBytes = 1024 * 1024;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
// Text per language ("de", "en", ...); a plain string is stored under the empty language and applies to all.
struct LocalizedText {
    std::vector<std::pair<std::string, std::string>> texts{};

    [[nodiscard]] bool empty() const noexcept { return texts.empty(); }
    // Best text for a language: exact, then "en", then the language-less text, then the first one; "" if empty.
    [[nodiscard]] std::string_view get(std::string_view language) const noexcept;
};

struct ApiVersion {
    std::uint32_t major = 0;
    std::uint32_t revision = 0;
    bool operator==(const ApiVersion&) const = default;
};

struct Dependency {
    std::string id{};
    VersionRange range{};
    bool optional = false;
};

struct Conflict {
    std::string id{};
    VersionRange range{};
};

struct ScriptPaths {
    std::string sim{};  // empty = none
    std::string ui{};
};

struct Contents {
    std::vector<std::string> rules{};
    std::string texts{};
    std::string assets{};
    std::vector<std::string> maps{};
    std::optional<ScriptPaths> scripts{};
};

struct Setting {
    enum class Type : std::uint8_t { boolean, integer, choice };
    std::string id{};
    Type type = Type::boolean;
    bool default_bool = false;
    std::int64_t default_int = 0;
    std::string default_choice{};
    std::optional<std::int64_t> min{};
    std::optional<std::int64_t> max{};
    std::vector<std::string> choices{};
    LocalizedText name{};
    LocalizedText description{};
};

struct ModManifest {
    int manifest = kManifestFormat;
    std::string id{};
    LocalizedText name{};
    LocalizedText description{};
    Semver version{};
    std::vector<std::string> authors{};
    std::string license{};
    std::string homepage{};
    VersionRange game{};
    std::optional<ApiVersion> api{};
    std::vector<std::string> editions{"any"};
    std::vector<Dependency> dependencies{};
    std::vector<Conflict> conflicts{};
    std::vector<std::string> load_after{};
    std::vector<std::string> load_before{};
    Contents contents{};
    std::vector<Setting> settings{};
    std::vector<std::string> recommends_options{};
    bool remake_only = false;
    std::vector<std::string> tags{};
};

struct ManifestError {
    std::string pointer{};  // RFC 6901, "" = whole document
    std::string value{};    // compact JSON of the offending value, "(missing)" for absent properties
    std::string message{};  // what is wrong
    // "/dependencies/foo: "1.x" is not a version range"
    [[nodiscard]] std::string to_string() const;
};

struct ManifestResult {
    std::optional<ModManifest> manifest{};  // set exactly when errors is empty
    std::vector<ManifestError> errors{};
    [[nodiscard]] bool ok() const noexcept { return errors.empty(); }
};
// NOLINTEND(readability-redundant-member-init)

// A mod id: 2 to 48 characters a-z, 0-9 and _, starting with a letter, not a reserved name.
[[nodiscard]] bool is_valid_mod_id(std::string_view id) noexcept;

// Parses and validates the text of a mod.json. Never throws for bad input.
[[nodiscard]] ManifestResult parse_manifest(std::string_view text);

// Reads `<folder>/mod.json` (or a mod.json file path) and validates it; read errors become a ManifestError with the
// file path. Logs every error as WARN in module "mods".
[[nodiscard]] ManifestResult load_manifest_file(const std::filesystem::path& path);

}  // namespace oa4::mods
