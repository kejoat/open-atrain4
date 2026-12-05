#pragma once
// Writing a mod package as a .zip (libzip, D10; roadmap M9.11: the editor's map packages). The archive is built in
// memory with deflate and then written in one go, so a failed export never leaves a half-written zip behind. The
// entries must already follow the package path rules (zip_reader.hpp); read_package checks the result.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace oa4::mods {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ZipFile {
    std::string path{};  // '/' separators, relative
    std::vector<std::uint8_t> data{};
};
// NOLINTEND(readability-redundant-member-init)

// The zip bytes, or nullopt with `error` set.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> build_zip(std::span<const ZipFile> entries, std::string& error);
// Builds the zip and writes it to `path` (replacing an existing file). Returns the reason on failure.
[[nodiscard]] std::optional<std::string> write_zip(const std::filesystem::path& path, std::span<const ZipFile> entries);

}  // namespace oa4::mods
