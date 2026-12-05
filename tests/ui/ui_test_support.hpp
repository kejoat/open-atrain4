#pragma once
// Synthetic fonts, windows and pictures for the ui tests (no game data).
#include <map>
#include <string>
#include <vector>

#include "oa4/formats/font.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/ui/desktop.hpp"

namespace oa4::ui::test {

// 16-row font with `count` glyphs; every glyph is empty except those listed in `solid` (all pixels set) and
// `left_column` (only the leftmost pixel column set).
inline formats::BitmapFont make_font(std::uint32_t height, std::string solid, std::string left_column = "",
                                     formats::FontVariant variant = formats::FontVariant::large) {
    const std::size_t count = height == 16 ? 128 : 68;
    std::vector<std::uint8_t> rows(count * height, 0);
    for (const char c : solid) {
        for (std::uint32_t r = 0; r < height; ++r) {
            rows[(static_cast<std::size_t>(c) - 0x20) * height + r] = 0xFF;
        }
    }
    for (const char c : left_column) {
        for (std::uint32_t r = 0; r < height; ++r) {
            rows[(static_cast<std::size_t>(c) - 0x20) * height + r] = 0x80;
        }
    }
    return formats::BitmapFont("TEST", variant, height, std::move(rows));
}

inline formats::FmtRecord rec(char type, std::vector<std::int32_t> numbers, std::string text = "") {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

inline formats::FmtWindow win(std::uint32_t id, std::uint32_t w, std::uint32_t h,
                              std::vector<formats::FmtRecord> recs) {
    formats::FmtWindow x;
    x.id = id;
    x.width = w;
    x.height = h;
    x.records = std::move(recs);
    return x;
}

// A file with `count` empty windows where `custom` replaces some.
inline formats::A4Fmt make_fmt(std::size_t count, std::vector<formats::FmtWindow> custom) {
    std::vector<formats::FmtWindow> all;
    for (std::size_t i = 0; i < count; ++i) {
        all.push_back(win(static_cast<std::uint32_t>(i), 0, 0, {}));
    }
    for (auto& c : custom) {
        all.at(c.id) = std::move(c);
    }
    return formats::A4Fmt(std::move(all));
}

class FakePictures final : public PictureSource {
public:
    std::map<std::string, formats::IndexedImage> images;
    const formats::IndexedImage* picture(std::string_view name) override {
        const auto it = images.find(std::string{name});
        return it == images.end() ? nullptr : &it->second;
    }
    void add(const std::string& name, std::uint32_t w, std::uint32_t h, std::uint8_t value) {
        images[name] = formats::IndexedImage{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h, value)};
    }
    std::map<std::string, std::vector<std::uint8_t>> files;  // data_file() contents by name
    std::vector<std::uint8_t> data_file(std::string_view name) override {
        const auto it = files.find(std::string{name});
        return it == files.end() ? std::vector<std::uint8_t>{} : it->second;
    }
};

// Arrow-like cursor: mask 0 in the top-left 3 x 3 block, colour 0xFF.
inline CursorImage test_cursor() {
    CursorImage c;
    c.mask.fill(0xFF);
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            c.mask[static_cast<std::size_t>(r * 16 + col)] = 0;
            c.colour[static_cast<std::size_t>(r * 16 + col)] = 0xFF;
        }
    }
    return c;
}

}  // namespace oa4::ui::test
