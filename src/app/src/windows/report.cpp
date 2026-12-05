// Bericht: the report, windows 73-77, Esc-only close; also the annual report on 1 April (ui.md 12). Package G5.
// Until then the remake's one-page balance sheet stands in; the opening command report_open is issued by the registry.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> report(const WindowEntry& entry) {
    return make_legacy_window(entry, LegacyWindow::report);
}

}  // namespace oa4::app::factory
