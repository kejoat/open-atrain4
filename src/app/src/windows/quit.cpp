// Beenden: the confirmation window 13 (ui.md 17). Package G10. Until then the game quits at once.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> quit(const WindowEntry& entry) {
    return make_legacy_window(entry, LegacyWindow::quit);
}

}  // namespace oa4::app::factory
