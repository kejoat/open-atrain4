// Umsatz: the sales bar, windows 70-72, non-modal (ui.md 11). Package G4.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> sales_bar(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
