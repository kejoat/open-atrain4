// Optionen in A4.FMT form, window 93 (ui.md 17). Package G10. Until then the remake's options window stands in.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> options(const WindowEntry& entry) {
    return make_legacy_window(entry, LegacyWindow::options);
}

}  // namespace oa4::app::factory
