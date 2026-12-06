#pragma once
// What the System-menu windows (Optionen, Spieltakt, Pause Prog., Beenden; package G10, docs/spec/ui.md 17) use of
// the app besides WindowContext: the settings, the System menu under the window, the programmed pause and the original
// options the remake has no feature for yet. Implemented by GameApp and by test fakes.
#include <cstdint>

#include "oa4/app/user_data.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::app {

// The programmed pause of window 11 (Pause Prog.; the original keeps it in DS:0x0FD2..0x0FD8, saves.md): on / off and
// a date; when the game clock reaches it the game stops and banner 15 asks for a click.
struct PauseProgram {
    bool on = false;
    bool set = false;  // a date was chosen (else the window starts with the current date)
    int year = 1;      // 1..999 ("J 001")
    int month = 4;     // 1..12
    int day = 1;       // 1..days of the month

    // True when the program is on and the game date is the programmed one or later.
    [[nodiscard]] bool due(int game_year, int game_month, int game_day) const noexcept;
    // Keeps the day inside the month of the programmed date (sim::days_in_month).
    void clamp_day() noexcept;
    friend bool operator==(const PauseProgram&, const PauseProgram&) = default;
};

// Original options of window 93 for which the remake has no feature yet: the choice is kept for the session so the
// buttons behave like the original's (RASTER, SYMBOLLEISTE, MUSIK); effects come with the map grid, the quick panel
// (G1) and the music buttons of G12.
struct SystemUiState {
    PauseProgram pause{};
    int music_mode = 1;       // 0 = OHNE, 1..4 = FRUEHLING, SOMMER, HERBST, WINTER (DIP.DAT word 0, economy.md 13.1)
    bool grid = true;         // RASTER: DS:0x0EE2 = 4
    bool quick_menu = false;  // SYMBOLLEISTE: DS:0x0EE4
    friend bool operator==(const SystemUiState&, const SystemUiState&) = default;
};

class SystemServices {
public:
    SystemServices() = default;
    SystemServices(const SystemServices&) = delete;
    SystemServices& operator=(const SystemServices&) = delete;
    SystemServices(SystemServices&&) = delete;
    SystemServices& operator=(SystemServices&&) = delete;
    virtual ~SystemServices() = default;

    [[nodiscard]] virtual Settings& settings() = 0;
    // The settings changed: applies and saves them (clock format, scrolling options, language, ...).
    virtual void settings_changed() = 0;
    // Spieltakt 0..80.
    virtual void set_speed(int speed) = 0;
    [[nodiscard]] virtual SystemUiState& ui_state() = 0;
    // Top-left corner of the window of System-menu item `item` (ui.md 5.3, 17) for a window of `size`.
    [[nodiscard]] virtual render::Point menu_window_position(std::uint16_t item, render::Size size) const = 0;
    // The window opens from the System menu: the menu stays drawn behind it (the original's sub-window loops run
    // inside the menu loop, ui.md 5.3) and takes the input again when the window closes.
    virtual void cover_system_menu() = 0;
    // Beenden confirmed.
    virtual void request_quit() = 0;
    // Remake extra of the Beenden window: end the running game and show the title screen. Default: no game to end.
    virtual void return_to_main_menu() {}
    // The running game changed since it was started, loaded or saved (the main menu button asks before dropping it).
    [[nodiscard]] virtual bool game_unsaved() const { return false; }
};

}  // namespace oa4::app
