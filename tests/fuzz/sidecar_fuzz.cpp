// libFuzzer target (M8.13): an OPENA4.JSON from a foreign save is untrusted. Arbitrary text must never crash; an
// accepted sidecar keeps its bounds, and what it writes back reads again to the same records.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_sidecar <corpus dir>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "oa4/formats/error.hpp"
#include "oa4/save/sidecar.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using oa4::save::Sidecar;
    Sidecar s;
    try {
        s = Sidecar::from_json_text(std::string_view(reinterpret_cast<const char*>(data), size));
    } catch (const oa4::formats::FormatError&) {
        return 0;  // malformed JSON: rejected
    }
    if (s.mods.size() > 256 || s.pending_events.size() > 1024 || s.unknown.keys().size() > 256) {
        __builtin_trap();
    }
    const Sidecar again = Sidecar::from_json_text(s.to_json_text());  // must not throw
    if (again.mods != s.mods || again.pending_events.size() != s.pending_events.size()) {
        __builtin_trap();
    }
    return 0;
}
