// Building and land tools 10-19, airport 22, port 23 (windows 40-49, 52, 53; ui.md 16.2). Package G2c.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> building_tools(const WindowEntry& entry) {
    return factory::tool_session(entry);
}

}  // namespace oa4::app::factory
