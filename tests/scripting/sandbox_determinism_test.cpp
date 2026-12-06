// Determinism check (M8.7): data/determinism.lua must print exactly data/determinism.expected on every platform CI
// builds, and use the same number of VM instructions. On a mismatch the actual output is written next to the test
// binary (determinism.actual) for comparison.

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

#include "oa4_test_paths.hpp"
#include "scripting_test_util.hpp"

using oa4::scripting::CallResult;
using oa4::scripting::test::Harness;

namespace {

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string normalized;  // git may check text files out with CRLF on Windows
    normalized.reserve(text.size());
    for (const char c : text) {
        if (c != '\r') {
            normalized.push_back(c);
        }
    }
    return normalized;
}

std::string run_reference(Harness& h) {
    const std::filesystem::path dir = OA4_SCRIPTING_DATA_DIR;
    const CallResult result = h.box->run("determinism.lua", read_text(dir / "determinism.lua"));
    INFO(result.message << "\n" << result.traceback);
    REQUIRE(result.ok());
    std::ostringstream out;
    for (const std::string& line : h.printed) {
        out << line << '\n';
    }
    for (const std::string& effect : h.stub.effects) {
        out << "effect: " << effect << '\n';
    }
    out << "instructions: " << result.instructions << '\n';
    return out.str();
}

}  // namespace

TEST_CASE("determinism: the reference script prints the recorded output", "[scripting][determinism]") {
    Harness h;
    h.stub.values["cash"] = 125000;
    const std::string actual = run_reference(h);
    const std::string expected = read_text(std::filesystem::path(OA4_SCRIPTING_DATA_DIR) / "determinism.expected");
    if (actual != expected) {
        std::ofstream("determinism.actual", std::ios::binary) << actual;
    }
    CHECK(actual == expected);
}

TEST_CASE("determinism: two fresh states give the same output", "[scripting][determinism]") {
    Harness first;
    Harness second;
    first.stub.values["cash"] = 1;
    second.stub.values["cash"] = 1;
    CHECK(run_reference(first) == run_reference(second));
}
