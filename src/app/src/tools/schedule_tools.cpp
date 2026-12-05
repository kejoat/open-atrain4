// Schedules: tools 4 / 9 (windows 34, 39) with the month window 28 and window 23 (ui.md 16.4). Package G3.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> schedule_tools(const WindowEntry& entry) {
    return factory::tool_session(entry);
}

}  // namespace oa4::app::factory
