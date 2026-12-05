// Spielinfo: window 5 and its sub-windows 6-9, the BMP export 29 and its error windows 59 / 92 (ui.md 17).
// Package G11. Until then the remake's info window stands in for window 5.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> info(const WindowEntry& entry) {
    if (entry.fmt_id == 5) {
        return make_legacy_window(entry, LegacyWindow::info);
    }
    if (entry.fmt_id == 29 || entry.fmt_id == 59 || entry.fmt_id == 92) {
        return bmp_export(entry);  // G10: the export window and its error banners (bmp_export.cpp)
    }
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
