// Every test case starts with the windows' run-long memory cleared (tool modes, chosen variants, the Boerse's
// remembered row ...), so the result never depends on the order the cases run in (`--order rand`, `--shard-*`).
#include "oa4/app/window_memory.hpp"

#include <catch2/catch_test_case_info.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "../../src/app/src/tools/tool_session.hpp"

namespace {

class WindowMemoryListener : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;
    void testCaseStarting(const Catch::TestCaseInfo& /*info*/) override { oa4::app::reset_window_memory(); }
};

}  // namespace

CATCH_REGISTER_LISTENER(WindowMemoryListener)

TEST_CASE("window memory: reset_window_memory clears what the windows remember", "[app][windows]") {
    namespace tools = oa4::app::tools;
    tools::tool_mode(12) = 1;
    oa4::app::reset_window_memory();
    CHECK(tools::tool_mode(12) == 0);
}
