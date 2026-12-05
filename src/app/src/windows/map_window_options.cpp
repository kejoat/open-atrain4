// Map-window windows of the right panel: 20 ANZEIGE, 21 180-degree view, 22 EBENE and the SCHNELLGANG banner 27
// (ui.md 4.4, 17). Package G10.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> map_window_options(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
