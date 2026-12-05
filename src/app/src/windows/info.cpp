// Spielinfo: window 5 and its sub-windows 6-9 (game_info.cpp), the BMP export 29 and its error windows 59 / 92 (ui.md
// 17; bmp_export.cpp). Package G11.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> info(const WindowEntry& entry) {
    if (entry.fmt_id >= 5 && entry.fmt_id <= 8) {
        return game_info(entry);  // windows 5-9 in game_info.cpp
    }
    if (entry.fmt_id == 29 || entry.fmt_id == 59 || entry.fmt_id == 92) {
        return bmp_export(entry);  // G10: the export window and its error banners (bmp_export.cpp)
    }
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
