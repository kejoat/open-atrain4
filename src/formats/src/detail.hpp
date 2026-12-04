#pragma once

// Internal helpers (not installed): error message building.
#include <cstdint>
#include <sstream>
#include <string>

#include "oa4/formats/error.hpp"

namespace oa4::formats::detail {

// "0x1f40" style hex for offsets in messages.
inline std::string hex(std::uint64_t v) {
    std::ostringstream os;
    os << "0x" << std::hex << v;
    return os.str();
}

// Concatenates the parts into one message and throws FormatError.
template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

}  // namespace oa4::formats::detail
