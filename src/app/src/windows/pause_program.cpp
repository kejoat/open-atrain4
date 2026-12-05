// Pause Prog., window 11, and the banner 15 when the programmed pause fires (ui.md 17). Package G10.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> pause_program(const WindowEntry& entry) {
    if (entry.fmt_id == 11) {
        return make_legacy_window(entry, LegacyWindow::pause_program);  // the remake's pause window stands in
    }
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
