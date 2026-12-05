// libFuzzer target (M8.13): the "storage" text of a mod record comes from a save. Arbitrary text must never crash
// the reader; text it accepts must come back from the writer in canonical form, stable on a second round.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_storage <corpus dir>
#include <lua.h>

#include <climits>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "oa4/scripting/sandbox.hpp"
#include "oa4/scripting/storage.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace oa4::scripting;
    static std::unique_ptr<Sandbox> box;
    if (box == nullptr || box->suspended()) {  // bad input is expected: errors must not suspend the shared state
        box = std::make_unique<Sandbox>(SandboxConfig{.mod_id = "fuzz",
                                                      .version = "0.0.0",
                                                      .context = Context::sim,
                                                      .limits = {.max_errors = INT_MAX},
                                                      .source = {},
                                                      .print = {}});
    }
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    std::string first;
    std::string second;
    const CallResult r = box->protect("fuzz", [&](lua_State* lua) {
        push_storage(lua, text);
        first = storage_text(lua, -1);
        push_storage(lua, first);
        second = storage_text(lua, -1);
        lua_settop(lua, 0);
    });
    if (r.ok() && first != second) {
        __builtin_trap();
    }
    return 0;
}
