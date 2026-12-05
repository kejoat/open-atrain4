// Bank in A4.FMT form: windows 83 / 84 (ui.md 15.2). Package G9. Until then the remake's bank window
// (GameApp::open_bank, with the bank_open command) stands in.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> bank(const WindowEntry& entry) {
    return make_legacy_window(entry, LegacyWindow::bank);
}

}  // namespace oa4::app::factory
