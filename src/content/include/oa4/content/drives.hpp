#pragma once
// Optical drives the first-run import offers as sources (ADR 0004, docs/installer.md). A drive is imported as a
// folder source (its mounted file system); reading CD audio from a drive is not implemented yet.
//
// Windows: every drive letter of type DRIVE_CDROM. Linux: every mounted iso9660/udf file system (/proc/self/mounts).
// Other systems: none (the player picks the mount point as a folder).
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::content {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct OpticalDrive {
    std::filesystem::path root{};  // "D:\" or the mount point
    std::string label{};           // volume label, may be empty
    bool has_medium = false;       // a disc is inserted and readable
};
// NOLINTEND(readability-redundant-member-init)

// Never throws; problems are logged at DEBUG (an empty list is a normal answer).
[[nodiscard]] std::vector<OpticalDrive> optical_drives();

// Parses the text of /proc/self/mounts (exposed for tests): mount points of iso9660 and udf file systems, octal
// escapes like \040 decoded.
[[nodiscard]] std::vector<OpticalDrive> parse_optical_mounts(std::string_view mounts);

}  // namespace oa4::content
