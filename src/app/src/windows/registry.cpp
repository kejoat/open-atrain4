// The window registry (registry.hpp): one entry per window, panel and tool of docs/spec/ui.md 8.1, pre-filled by
// package G0b. Later packages do not edit this table: they implement the factory in their own file (factories.hpp).
#include "oa4/app/windows/registry.hpp"

#include <optional>
#include <utility>
#include <vector>

#include "factories.hpp"

namespace oa4::app {
namespace {

WindowEntry entry(std::string_view name, Trigger trigger, std::uint16_t event, std::int32_t fmt_id,
                  std::string_view title, std::string_view package, WindowFactory make,
                  std::optional<sim::cmd::Command> open_command = std::nullopt) {
    return {.name = name,
            .trigger = trigger,
            .event = event,
            .fmt_id = fmt_id,
            .title = title,
            .package = package,
            .open_command = std::move(open_command),
            .make = make};
}

std::vector<WindowEntry> make_registry() {
    using T = Trigger;
    namespace f = factory;
    // Tools: event 0x100 + k opens tool k with window k + 30 (ui.md 16.1, 16.2).
    return {
        entry("sales_bar", T::bottom_bar, 0x89, 70, "UMSATZ", "G4", &f::sales_bar),
        entry("report", T::bottom_bar, 0x8A, 73, "BERICHT", "G5", &f::report, sim::cmd::ReportOpen{}),
        entry("subsidiaries", T::bottom_bar, 0x8B, 78, "FILIALEN", "G6", &f::subsidiaries,
              sim::cmd::SubsidiaryMarketOpen{}),
        entry("growth", T::bottom_bar, 0x8C, 80, "WACHSTUM", "G7", &f::growth, sim::cmd::GrowthOpen{}),
        entry("stock_market", T::bottom_bar, 0x8D, 81, "BÖRSE", "G8", &f::stock_market),
        entry("bank", T::bottom_bar, 0x8E, 83, "BANK", "G9", &f::bank),
        entry("submenu_trains", T::left_panel, 0x80, -1, "BUSSE & ZÜGE", "G1", &f::left_panel),
        entry("submenu_build", T::left_panel, 0x82, -1, "BAUEN", "G1", &f::left_panel),
        entry("submenu_project", T::left_panel, 0x83, -1, "PROJEKT", "G1", &f::left_panel),
        entry("vehicle_panel", T::child, 0, -1, "FAHRZEUGE (RECHTS)", "G13", &f::vehicle_panel),
        entry("tool_rail", T::tool, 0x100, 30, "GLEIS", "G2a", &f::track_tools),
        entry("tool_train_placement", T::tool, 0x101, 31, "INVENTAR", "G3", &f::vehicle_tools),
        entry("tool_train_purchase", T::tool, 0x102, 32, "ZUGAUSWAHL", "G3", &f::vehicle_tools),
        entry("tool_station", T::tool, 0x103, 33, "BAHNHOF", "G2b", &f::station_tools),
        entry("tool_train_schedule", T::tool, 0x104, 34, "ZUG-FAHRPLAN", "G3", &f::schedule_tools),
        entry("tool_road", T::tool, 0x105, 35, "FAHRBAHN", "G2a", &f::track_tools),
        entry("tool_bus_placement", T::tool, 0x106, 36, "FAHRZEUGE", "G3", &f::vehicle_tools),
        entry("tool_bus_purchase", T::tool, 0x107, 37, "BUSAUSWAHL", "G3", &f::vehicle_tools),
        entry("tool_bus_stop", T::tool, 0x108, 38, "HALTESTELLE", "G2b", &f::station_tools),
        entry("tool_bus_schedule", T::tool, 0x109, 39, "BUS-FAHRPLAN", "G3", &f::schedule_tools),
        entry("tool_factory", T::tool, 0x10A, 40, "FABRIK", "G2c", &f::building_tools),
        entry("tool_leisure", T::tool, 0x10B, 41, "VERGNÜGUNG", "G2c", &f::building_tools),
        entry("tool_hotel", T::tool, 0x10C, 42, "HOTEL", "G2c", &f::building_tools),
        entry("tool_shop", T::tool, 0x10D, 43, "KAUFHAUS", "G2c", &f::building_tools),
        entry("tool_resort", T::tool, 0x10E, 44, "GOLFCLUB", "G2c", &f::building_tools),
        entry("tool_park", T::tool, 0x10F, 45, "STADTPARK", "G2c", &f::building_tools),
        entry("tool_landmark", T::tool, 0x110, 46, "WAHRZEICHEN", "G2c", &f::building_tools),
        entry("tool_housing", T::tool, 0x111, 47, "WOHNUNGEN", "G2c", &f::building_tools),
        entry("tool_office", T::tool, 0x112, 48, "BÜROHAUS", "G2c", &f::building_tools),
        entry("tool_land", T::tool, 0x113, 49, "BAULAND", "G2c", &f::building_tools),
        entry("tool_tunnel", T::tool, 0x114, 50, "TUNNEL", "G2a", &f::track_tools),
        entry("tool_bridge", T::tool, 0x115, 51, "BRÜCKE", "G2a", &f::track_tools),
        entry("tool_airport", T::tool, 0x116, 52, "FLUGHAFEN", "G2c", &f::building_tools),
        entry("tool_port", T::tool, 0x117, 53, "HAFEN", "G2c", &f::building_tools),
        entry("tool_monorail", T::tool, 0x118, 54, "S-BAHN", "G2a", &f::track_tools),
        entry("tool_hgv", T::tool, 0x119, 55, "HGV", "SP.1", &f::super_project,
              sim::cmd::SuperProjectOpen{.project = 0}),
        entry("tool_maglev", T::tool, 0x11A, 56, "SCHWEBEBAHN", "SP.1", &f::super_project,
              sim::cmd::SuperProjectOpen{.project = 1}),
        // Remake (#81, Modern only): no A4.FMT window; 157 names its own built window (A4.FMT has 96).
        entry("tool_demolish", T::tool, 0x11B, 157, "ABREISSEN", "#81", &f::building_tools),
        entry("schedule_months", T::child, 0, 28, "SPEZIAL", "G3", &f::schedule_tools),
        entry("schedule_hours", T::child, 0, 23, "FAHRPLAN", "G3", &f::schedule_tools),
        entry("options", T::system_menu, 0xA3, 93, "OPTIONEN", "G10", &f::options),
        entry("info", T::system_menu, 0xA4, 5, "INFORMATION", "G11", &f::info),
        entry("speed", T::system_menu, 0xA5, 10, "GESCHWINDIGKEIT", "G10", &f::speed),
        entry("pause_program", T::system_menu, 0xA6, 11, "PROGRAMMIERUNG PAUSE", "G10", &f::pause_program),
        entry("quit", T::system_menu, 0xA7, 13, "BEENDEN", "G10", &f::quit),
        entry("pause_banner", T::child, 0, 15, "ZEITGEBER-PAUSE", "G10", &f::pause_program),
        entry("display_mode", T::child, 0, 20, "ANZEIGE", "G10", &f::map_window_options),
        entry("view_rotate", T::child, 0, 21, "180 GRAD", "G10", &f::map_window_options),
        entry("view_level", T::child, 0, 22, "EBENE", "G10", &f::map_window_options),
        // Remake (#320, Modern only): the overlay menu beside the panel's square button; no A4.FMT window.
        entry("overlay_menu", T::child, 0, -1, "OVERLAY", "#320", &f::overlay_menu),
        entry("fast_forward_banner", T::child, 0, 27, "SCHNELLGANG", "G10", &f::map_window_options),
        entry("online_codes", T::child, 0, -1, "CODES", "G10", &f::map_window_options),
        entry("info_overview", T::child, 0, 6, "GESAMTPLAN", "G11", &f::info),
        entry("info_lines", T::child, 0, 7, "LINIEN", "G11", &f::info),
        entry("info_diagram", T::child, 0, 8, "DIAGRAMM", "G11", &f::info),
        entry("info_name_bar", T::child, 0, 9, "STADT / BAHN-NAME", "G11", &f::info),
        entry("bmp_export", T::child, 0, 29, "BMP-ABZUG", "G11", &f::info),
        entry("disk_error", T::child, 0, 59, "SCHREIBFEHLER", "G11", &f::info),
        entry("bmp_write_error", T::child, 0, 92, "BMP-SCHREIBFEHLER", "G11", &f::info),
        entry("station_window", T::map_click, 0xA0, 86, "BAHNHOF", "G2b", &f::station_window),
        entry("bus_stop_window", T::child, 0, 87, "HALTESTELLE", "G2b", &f::station_window),
        entry("text_input", T::child, 0, 19, "EDIT", "G0b", &f::text_input),
        entry("question", T::child, 0, -1, "FRAGE", "#133", &f::question),
        entry("annual_report", T::child, 0, 73, "JAHRESBERICHT", "G5", &f::report),
    };
}

}  // namespace

std::span<const WindowEntry> window_registry() {
    static const std::vector<WindowEntry> entries = make_registry();
    return entries;
}

const WindowEntry* find_window(std::string_view name) noexcept {
    for (const WindowEntry& e : window_registry()) {
        if (e.name == name) {
            return &e;
        }
    }
    return nullptr;
}

const WindowEntry* find_window(Trigger trigger, std::uint16_t event) noexcept {
    if (event == 0) {
        return nullptr;
    }
    for (const WindowEntry& e : window_registry()) {
        if (e.trigger == trigger && e.event == event) {
            return &e;
        }
    }
    return nullptr;
}

const WindowEntry* find_window_by_fmt(std::int32_t fmt_id) noexcept {
    for (const WindowEntry& e : window_registry()) {
        if (e.fmt_id == fmt_id && fmt_id >= 0) {
            return &e;
        }
    }
    return nullptr;
}

}  // namespace oa4::app
