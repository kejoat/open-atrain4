// Station / bus-stop window 86 / 87 from a map click (ui.md 16.6). Package G2b. The map click reaches this
// factory on every click without a tool, so the stub stays silent instead of showing a message each time.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> station_window(const WindowEntry& entry) {
    return make_silent_window(entry);
}

}  // namespace oa4::app::factory
