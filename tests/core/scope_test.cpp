#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <thread>

#include "oa4/core/log.hpp"

namespace {

void nest(int remaining, std::size_t& deepest_seen) {
    OA4_LOG_SCOPE("Nest", "remaining={}", remaining);
    deepest_seen = std::max(deepest_seen, oa4::log::current_scopes().size());
    if (remaining > 0) {
        nest(remaining - 1, deepest_seen);
    }
}

}  // namespace

TEST_CASE("scopes are pushed and popped in LIFO order with their values", "[core][log][scope]") {
    REQUIRE(oa4::log::current_scopes().empty());
    {
        OA4_LOG_SCOPE("LoadMap", "file={} slot={}", "TEST.MAP", 3);
        {
            OA4_LOG_SCOPE("ParseHeader");
            const auto scopes = oa4::log::current_scopes();
            REQUIRE(scopes.size() == 2);
            CHECK(scopes[0].name == "LoadMap");
            CHECK(scopes[0].values == "file=TEST.MAP slot=3");
            CHECK(scopes[1].name == "ParseHeader");
            CHECK(scopes[1].values.empty());
            CHECK(scopes[1].file.ends_with("scope_test.cpp"));
            CHECK(scopes[1].line > 0);
            CHECK(!(scopes[1].function.empty()));
        }
        const auto scopes = oa4::log::current_scopes();
        REQUIRE(scopes.size() == 1);
        CHECK(scopes[0].name == "LoadMap");
    }
    CHECK(oa4::log::current_scopes().empty());
}

TEST_CASE("long scope values are truncated", "[core][log][scope]") {
    const std::string big(500, 'x');
    OA4_LOG_SCOPE("Big", "data={}", big);
    const auto scopes = oa4::log::current_scopes();
    REQUIRE(scopes.size() == 1);
    CHECK(scopes[0].values.size() == oa4::log::detail::kScopeValueChars - 1);
    CHECK(scopes[0].values.starts_with("data=xxx"));
    CHECK(scopes[0].values.ends_with("..."));
}

TEST_CASE("scopes deeper than the fixed stack are counted but not stored", "[core][log][scope]") {
    std::size_t deepest = 0;
    nest(static_cast<int>(oa4::log::detail::kMaxScopeDepth) + 8, deepest);
    CHECK(deepest == oa4::log::detail::kMaxScopeDepth);
    CHECK(oa4::log::current_scopes().empty());  // balanced again after unwinding
}

TEST_CASE("scope stacks are per thread", "[core][log][scope]") {
    OA4_LOG_SCOPE("MainThread");
    std::size_t other_count = 0;
    std::string other_name;
    std::thread worker{[&] {
        OA4_LOG_SCOPE("Worker", "id={}", 1);
        const auto scopes = oa4::log::current_scopes();
        other_count = scopes.size();
        other_name = scopes.empty() ? "" : scopes[0].name;
    }};
    worker.join();
    CHECK(other_count == 1);
    CHECK(other_name == "Worker");
    const auto scopes = oa4::log::current_scopes();
    REQUIRE(scopes.size() == 1);
    CHECK(scopes[0].name == "MainThread");
}
