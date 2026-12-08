#include "oa4/ui/clock.hpp"

#include <format>
#include <optional>

#include "oa4/formats/error.hpp"
#include "oa4/formats/exe_layout.hpp"

namespace oa4::ui {
namespace {

constexpr std::uint8_t kBackground = 12;
constexpr std::uint32_t kRows = 10;
constexpr std::int32_t kNumberPitch = 9;

void put_text(Canvas& c, const formats::BitmapFont& f, std::string_view s, std::int32_t x, std::int32_t y) {
    for (const char ch : s) {
        c.glyph_inverse(f, static_cast<std::uint8_t>(ch), x, y, kBackground, kRows);
        x += 8;
    }
}

// Right-aligned number: `x` is the cell of the last digit; leading cells are blank.
void put_number(Canvas& c, const formats::BitmapFont& f, int value, int digits, std::int32_t x, std::int32_t y) {
    std::string s = std::to_string(value);
    if (static_cast<int>(s.size()) > digits) {
        s = s.substr(s.size() - static_cast<std::size_t>(digits));
    }
    s.insert(0, static_cast<std::size_t>(digits) - s.size(), ' ');
    // Numbers advance 9 pixels per digit (verified on the day and hour fields of several captures).
    std::int32_t pen = x - kNumberPitch * (digits - 1);
    for (const char ch : s) {
        c.glyph_inverse(f, static_cast<std::uint8_t>(ch), pen, y, kBackground, kRows);
        pen += kNumberPitch;
    }
}

std::uint32_t read_u16(std::span<const std::uint8_t> exe, std::size_t at) {
    return static_cast<std::uint32_t>(exe[at]) | (static_cast<std::uint32_t>(exe[at + 1]) << 8U);
}

}  // namespace

ClockNames read_clock_names_from_exe(std::span<const std::uint8_t> exe) {
    // A known build through its layout (issue #174); any other file with the reference offsets.
    const formats::ExeLayout* layout = formats::find_exe_layout(exe);
    const std::size_t ds_file = (layout != nullptr ? *layout : formats::reference_exe_layout()).ds_file;
    const std::optional<formats::ExeDgroup> dg =
        layout != nullptr ? std::optional{formats::ExeDgroup(exe, *layout)} : std::nullopt;
    ClockNames names;
    const auto table = [&](std::uint32_t pointer_ds, std::size_t count, auto&& out) {
        const std::size_t pointer_at = dg ? dg->at(pointer_ds, 2) : pointer_ds + ds_file;
        if (pointer_at + 2 > exe.size()) {
            throw formats::FormatError(std::format(
                "clock names: pointer at file offset {:#x} is outside the {}-byte file", pointer_at, exe.size()));
        }
        const std::size_t start = read_u16(exe, pointer_at) + ds_file;
        if (start + count * 3 > exe.size()) {
            throw formats::FormatError(std::format(
                "clock names: table at file offset {:#x} (+{} bytes) is outside the file", start, count * 3));
        }
        for (std::size_t i = 0; i < count; ++i) {
            out(i, std::string(reinterpret_cast<const char*>(exe.data()) + start + i * 3, 3));
        }
    };
    table(0x1ED4, 7, [&](std::size_t i, std::string s) { names.weekday[i] = std::move(s); });
    table(0x1F04, 12, [&](std::size_t i, std::string s) { names.month[i] = std::move(s); });
    names.english_order = layout != nullptr && !layout->is_reference();
    return names;
}

void draw_status_clock(Canvas& canvas, const formats::BitmapFont& font, const ClockNames& names, const ClockTime& t,
                       bool hour12, bool full, std::int32_t y_origin, std::int32_t x_offset) {
    const std::int32_t y = y_origin + 2;
    const std::int32_t d = x_offset;
    // Field positions of 1177:2154 (German) and of the English builds (1178:2158; verified in captures of both).
    struct Fields {
        std::int32_t weekday, day, month, year;  // text start, last digit cell, text start, last digit cell
    };
    const Fields f = names.english_order ? Fields{538, 520, 481, 465} : Fields{402, 446, 464, 570};
    if (full || t.hour == 0) {
        put_text(canvas, font, names.weekday.at(static_cast<std::size_t>(t.weekday)), d + f.weekday, y);
    }
    put_number(canvas, font, t.day, 2, d + f.day, y);
    if (full || t.day == 1) {
        put_text(canvas, font, names.month.at(static_cast<std::size_t>(t.month - 1)), d + f.month, y);
    }
    if (full || (t.month == 1 && t.day == 1)) {
        put_number(canvas, font, t.year, 3, d + f.year, y);
    }
    // Suffix first: the hour's last digit cell overlaps the suffix cell by one column and stays on top (verified).
    if (hour12) {
        if (full) {
            put_text(canvas, font, " ", d + 604, y);
        }
        put_text(canvas, font, t.hour < 12 ? "A" : "P", d + 612, y);
        if (full) {
            put_text(canvas, font, "M", d + 620, y);
        }
    } else if (full) {
        put_text(canvas, font, ":00", d + 604, y);
    }
    put_number(canvas, font, t.hour % (hour12 ? 12 : 24), 2, d + 597, y);
}

}  // namespace oa4::ui
