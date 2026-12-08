#pragma once
// Factories of the registered windows, one per source file (registry.cpp points the entries here). A package
// implements its window by replacing the body of its factory in its own file; registry.cpp is not edited.
#include <memory>

#include "oa4/app/windows/registry.hpp"

namespace oa4::app::factory {

// windows/<name>.cpp
std::unique_ptr<GameWindow> sales_bar(const WindowEntry& entry);           // G4
std::unique_ptr<GameWindow> report(const WindowEntry& entry);              // G5
std::unique_ptr<GameWindow> subsidiaries(const WindowEntry& entry);        // G6
std::unique_ptr<GameWindow> growth(const WindowEntry& entry);              // G7
std::unique_ptr<GameWindow> stock_market(const WindowEntry& entry);        // G8
std::unique_ptr<GameWindow> bank(const WindowEntry& entry);                // G9
std::unique_ptr<GameWindow> left_panel(const WindowEntry& entry);          // G1
std::unique_ptr<GameWindow> vehicle_panel(const WindowEntry& entry);       // G13
std::unique_ptr<GameWindow> text_input(const WindowEntry& entry);          // G0b remainder (needs the G0a grid widget)
std::unique_ptr<GameWindow> options(const WindowEntry& entry);             // G10
std::unique_ptr<GameWindow> speed(const WindowEntry& entry);               // G10
std::unique_ptr<GameWindow> pause_program(const WindowEntry& entry);       // G10
std::unique_ptr<GameWindow> quit(const WindowEntry& entry);                // G10
std::unique_ptr<GameWindow> map_window_options(const WindowEntry& entry);  // G10
std::unique_ptr<GameWindow> info(const WindowEntry& entry);                // G11
std::unique_ptr<GameWindow> game_info(const WindowEntry& entry);           // G11, called by info() for window 5
std::unique_ptr<GameWindow> bmp_export(const WindowEntry& entry);          // G10, called by info() for 29 / 59 / 92
std::unique_ptr<GameWindow> station_window(const WindowEntry& entry);      // G2b
std::unique_ptr<GameWindow> overlay_menu(const WindowEntry& entry);        // #320 (the remake's own)
std::unique_ptr<GameWindow> question(const WindowEntry& entry);            // #133 (the remake's own)

// tools/<name>.cpp
std::unique_ptr<GameWindow> track_tools(const WindowEntry& entry);     // G2a
std::unique_ptr<GameWindow> vehicle_tools(const WindowEntry& entry);   // G3
std::unique_ptr<GameWindow> station_tools(const WindowEntry& entry);   // G2b
std::unique_ptr<GameWindow> schedule_tools(const WindowEntry& entry);  // G3
std::unique_ptr<GameWindow> building_tools(const WindowEntry& entry);  // G2c
std::unique_ptr<GameWindow> super_project(const WindowEntry& entry);   // G2c

// tools/tool_session.cpp (G2a): the stub for tools without a window of their own yet; the shared session loop is
// tools::MapToolWindow (tools/tool_session.hpp).
std::unique_ptr<GameWindow> tool_session(const WindowEntry& entry);

}  // namespace oa4::app::factory
