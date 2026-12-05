#pragma once
// The windows and tools remember choices for the whole run, like the original's data segment (tool modes, chosen
// variants, the Boerse's row, ...). Process-wide state: a test (or a new program run in one process) calls
// reset_window_memory() so that no test depends on what an earlier one left behind.

namespace oa4::app {

void reset_window_memory() noexcept;

namespace tools {
void reset_tool_modes() noexcept;
void reset_building_tool_memory() noexcept;
void reset_station_tool_memory() noexcept;
void reset_track_tool_memory() noexcept;
void reset_vehicle_ui_memory();
}  // namespace tools

namespace factory {
void reset_stock_memory() noexcept;
}  // namespace factory

}  // namespace oa4::app
