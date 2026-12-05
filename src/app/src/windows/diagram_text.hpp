#pragma once
// Texts of the Spielinfo timetable (docs/spec/ui.md 17.3, 4a2b:0860 / 0f94): pure helpers of game_info.cpp, shared
// with its tests.
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace oa4::app::diagram_text {

// ZUGTYP: the model name with its spaces dropped, at most 8 characters read, ended by NUL or 'p', padded to 7.
inline std::string model_type(std::string_view name) {
    std::string out;
    for (std::size_t i = 0; i < 8 && i < name.size(); ++i) {
        if (name[i] == ' ') {
            continue;
        }
        if (name[i] == '\0' || name[i] == 'p') {
            break;
        }
        out.push_back(name[i]);
    }
    if (out.size() < 7) {
        out.resize(7, ' ');
    }
    return out;
}

// The arrow of a row: glyph pair 2c + 94 / 2c + 95 with c from the row flags (the table at 4a2b:0f94).
inline int arrow_kind(std::uint8_t flags) {
    static constexpr std::array<int, 16> kArrow{1, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
    return kArrow[flags & 15U];
}

// 28ad:08a2 with minutes 0 and no seconds: "HH:00".
inline std::string hour_cells(int hour) {
    std::string s = "00:00";
    s[0] = static_cast<char>('0' + hour / 10);
    s[1] = static_cast<char>('0' + hour % 10);
    return s;
}

// x of the vehicle's name in the header, relative to the page: 194 + 4 (30 - length) (screen 226 + ...).
inline std::int32_t name_x(std::size_t length) {
    return 194 + ((30 - static_cast<std::int32_t>(length)) & 0x1FFF) * 4;
}

}  // namespace oa4::app::diagram_text
