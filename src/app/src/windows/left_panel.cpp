// Left panel sub-menus (MENUC1B / MENUC3B / MENUC4B, quick panel MENUQK; ui.md 9). Package G1.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> left_panel(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
