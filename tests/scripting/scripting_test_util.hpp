#pragma once
// Test harness for the Lua sandbox: a sandbox with in-memory mod files, captured print() output and the host stub.

#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/scripting/host_stub.hpp"
#include "oa4/scripting/sandbox.hpp"

namespace oa4::scripting::test {

struct Harness {
    std::map<std::string, std::string, std::less<>> files;
    std::vector<std::string> printed;
    HostStub stub;
    std::unique_ptr<Sandbox> box;

    explicit Harness(Context context = Context::sim, Limits limits = {}) {
        SandboxConfig config;
        config.mod_id = "test.sandbox";
        config.context = context;
        config.limits = limits;
        config.source = [this](std::string_view path) -> std::optional<std::string> {
            const auto found = files.find(path);
            if (found == files.end()) {
                return std::nullopt;
            }
            return found->second;
        };
        config.print = [this](std::string_view text) { printed.emplace_back(text); };
        box = std::make_unique<Sandbox>(std::move(config));
        REQUIRE(stub.install(*box).ok());
    }

    CallResult run(std::string_view text) { return box->run("main.lua", text); }

    // Runs `text` and returns the last printed line (fails the test if the chunk fails or prints nothing).
    std::string eval(std::string_view text) {
        const CallResult result = run(text);
        INFO(result.message);
        REQUIRE(result.ok());
        REQUIRE_FALSE(printed.empty());
        return printed.back();
    }
};

}  // namespace oa4::scripting::test
