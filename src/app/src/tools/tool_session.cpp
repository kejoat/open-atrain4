// The tool session (tool_session 2142:000a, ui.md 16.1): window k + 30 at (16, 16), the session loop, map
// cursor, Esc / right click end. Package G2a. Until then every tool shows the stub message.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> tool_session(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
