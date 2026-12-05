#pragma once
// Semantic versions and version ranges as used in mod manifests (design docs/design/mod-api.md section 8.2).
//
// Version:  MAJOR.MINOR.PATCH[-prerelease], numbers without leading zeros and with at most 9 digits; no build
//           metadata. Ordering follows semver precedence (a prerelease sorts before its release).
// Range:    "*" | "X.Y.Z" (exactly that version) | "^X.Y.Z" | "~X.Y.Z" | comparators ">=X.Y.Z <X.Y.Z" (operators
//           >=, <=, >, <, =; separated by single spaces, all must hold). ^ keeps the left-most non-zero part,
//           ~ keeps MAJOR.MINOR. Range checks compare MAJOR.MINOR.PATCH only: a prerelease tag is ignored there.

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::mods {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Semver {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;
    std::string prerelease{};  // without the leading '-'; empty for a release

    [[nodiscard]] std::string to_string() const;
    bool operator==(const Semver& other) const = default;
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] std::optional<Semver> parse_semver(std::string_view text);
// Semver precedence (prerelease identifiers compared as in semver 2.0.0 section 11).
[[nodiscard]] std::strong_ordering compare_versions(const Semver& a, const Semver& b);

// NOLINTBEGIN(readability-redundant-member-init)
struct Comparator {
    enum class Op : std::uint8_t { eq, lt, le, gt, ge };
    Op op = Op::eq;
    Semver version{};
};

class VersionRange {
public:
    // nullopt if `text` is not a valid range.
    [[nodiscard]] static std::optional<VersionRange> parse(std::string_view text);

    [[nodiscard]] bool contains(const Semver& version) const;
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    [[nodiscard]] bool any() const noexcept { return comparators_.empty(); }
    [[nodiscard]] const std::vector<Comparator>& comparators() const noexcept { return comparators_; }

private:
    std::string text_{};
    std::vector<Comparator> comparators_{};  // empty = "*"
};
// NOLINTEND(readability-redundant-member-init)

}  // namespace oa4::mods
