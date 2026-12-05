// Station and bus-stop tools 3 / 8 (windows 33, 38; ui.md 16.2). Package G2b.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> station_tools(const WindowEntry& entry) {
    return factory::tool_session(entry);
}

}  // namespace oa4::app::factory
