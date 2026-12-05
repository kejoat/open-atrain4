// Vehicle tools: placement 1 / 6 and purchase 2 / 7 (windows 31, 36, 32, 37; ui.md 16.4). Package G3.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> vehicle_tools(const WindowEntry& entry) {
    return factory::tool_session(entry);
}

}  // namespace oa4::app::factory
