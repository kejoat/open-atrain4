// Right panel: vehicle number grid and vehicle info (ui.md 10). Package G13.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> vehicle_panel(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
