#pragma once

#include <stdexcept>

namespace oa4::formats {

// Error style of the whole formats module: every parser/reader throws FormatError (never returns error codes) and
// every message says what is wrong, where (file, offset/sector/line, field) and which values were found. Callers
// catch it once at the module boundary (e.g. in the CLI); I/O failures are reported the same way.
class FormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

}  // namespace oa4::formats
