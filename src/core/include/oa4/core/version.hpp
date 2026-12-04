#pragma once

#include <string_view>

namespace oa4 {

// Version of this build (semantic versioning, ADR 0013), set from the CMake project version.
struct Version {
    int major;
    int minor;
    int patch;
};

[[nodiscard]] Version version() noexcept;

// "OpenA4 0.1.0" style string for logs, crash reports and --version.
[[nodiscard]] std::string_view version_string() noexcept;

}  // namespace oa4
