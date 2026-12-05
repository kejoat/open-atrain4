// Spieltakt, window 10 (ui.md 17). Package G10. Until then the remake's speed window stands in.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> speed(const WindowEntry& entry) {
    return make_legacy_window(entry, LegacyWindow::speed);
}

}  // namespace oa4::app::factory
