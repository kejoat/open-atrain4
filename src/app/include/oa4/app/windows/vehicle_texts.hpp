#pragma once
// The executable's texts and colours of the right panel's vehicle info (docs/spec/ui.md 10): model names
// (DS:0x0A3C), state names (0x034E), speed classes (0x038C), the info labels (0x0BD4), the stop column titles of the
// Spielinfo diagram (0x0DB2) and the colour of the number-grid underline per model (DS:0x0042). Read from the user's
// own _.EXE at start-up; strings stay in the game's text encoding (ASC16 glyph codes), 7 or 6 characters padded with
// spaces as in the file.
#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace oa4::app {

struct VehicleTexts {
    static constexpr std::size_t kModels = 53;  // model 0 ("-------") and 1..52
    std::array<std::string, kModels> model_name{};
    std::array<std::string, kModels> type_name{};  // DS:0x07C0: PERSONENZUG, STADTBUS, ... (TECHNISCHE ANGABEN)
    std::array<std::string, 8> state_name{};
    std::array<std::string, 3> speed_name{};
    std::array<std::string, 7> label{};       // TYP:, KM/H:, ST:, PASSAGIERE:, GÜTER:, KOST:, ERTRAG:
    std::array<std::string, 2> stop_title{};  // diagram column title for trains / buses (as spelled in the file)
    // DS:0x0BB8: the 10-character titles of the number grids and the load box (1822:1ada, 1822:1df0), padded with
    // spaces as in the file: ZÜGE, BUSSE, PASSAGIERE, GÜTER, BUS, S-BAHN and "----------" (empty slot).
    std::array<std::string, 7> kind_title{};
    std::array<std::uint8_t, kModels> model_colour{};

    [[nodiscard]] bool loaded() const noexcept { return !label[0].empty(); }
};

// Throws formats::FormatError when a table lies outside the file.
[[nodiscard]] VehicleTexts read_vehicle_texts_from_exe(std::span<const std::uint8_t> exe);

}  // namespace oa4::app
