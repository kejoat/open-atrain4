// Track tools: rail 0, road 5, tunnel 20, bridge 21, monorail 24 (windows 30, 35, 50, 51, 54; ui.md 16.2, 16.3).
// Package G2a.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> track_tools(const WindowEntry& entry) {
    return factory::tool_session(entry);
}

}  // namespace oa4::app::factory
