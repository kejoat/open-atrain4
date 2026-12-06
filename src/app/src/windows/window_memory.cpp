#include "oa4/app/window_memory.hpp"

namespace oa4::app {

void reset_window_memory() noexcept {
    tools::reset_tool_modes();
    tools::reset_building_tool_memory();
    tools::reset_station_tool_memory();
    tools::reset_track_tool_memory();
    try {
        tools::reset_vehicle_ui_memory();
    } catch (...) {  // allocation failure while rebuilding the schedule selection: keep the old values
    }
    factory::reset_stock_memory();
    factory::reset_bank_memory();
    factory::reset_text_input_request();
    factory::reset_bmp_export_request();
}

}  // namespace oa4::app
