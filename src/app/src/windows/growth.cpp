// Wachstum: growth, window 80 (ui.md 14). Package G7.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> growth(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
