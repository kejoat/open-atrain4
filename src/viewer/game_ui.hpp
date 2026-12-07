#pragma once
// The original's UI data for the viewer's game-like screens (UI demo, map screen): pictures by file name, A4.FMT and
// the four fonts from a data folder, read at run time from the player's files; and the translation of platform key
// events into the UI layer's KeyInput.
#include <map>
#include <string>
#include <string_view>

#include "assets.hpp"
#include "data_set.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/input.hpp"

namespace oa4::viewer {

// SDL scancodes of the shift keys (USB HID usage ids); only right Shift scrolls the map (ui.md 4.2).
inline constexpr platform::Scancode kScancodeLeftShift = 225;
inline constexpr platform::Scancode kScancodeRightShift = 229;
// ... and of the Ctrl keys: held in a build tool, the tool works in remove mode (Modern, #120).
inline constexpr platform::Scancode kScancodeLeftCtrl = 224;
inline constexpr platform::Scancode kScancodeRightCtrl = 228;

// Pictures of a data folder by name, loaded on first use and cached.
class GamePictures final : public ui::PictureSource {
public:
    explicit GamePictures(const DataSet& data) : data_(data) {}
    const formats::IndexedImage* picture(std::string_view name) override;
    std::vector<std::uint8_t> data_file(std::string_view name) override;

private:
    const DataSet& data_;
    std::map<std::string, formats::IndexedImage> cache_;
};

// File of the data folder; throws std::runtime_error naming the file and folder when it is missing.
[[nodiscard]] const AssetFile& need_file(const DataSet& data, std::string_view name);

// A4.FMT, fonts and pictures. Throws std::runtime_error (missing files are named).
struct GameUiData {
    explicit GameUiData(const DataSet& data);
    GameUiData(const GameUiData&) = delete;
    GameUiData& operator=(const GameUiData&) = delete;

    [[nodiscard]] ui::UiResources resources(const formats::MessageTable* dial = nullptr,
                                            const formats::MessageTable* pname = nullptr) {
        return {&fmt, fonts, dial, pname, &pictures};
    }

    AssetCache cache;
    formats::A4Fmt fmt;
    GamePictures pictures;
    ui::FmtFonts fonts;
};

// Platform key event -> the UI layer's key (the caller tracks which Shift keys are held).
[[nodiscard]] ui::KeyInput translate_key(const platform::KeyEvent& key, bool shift_left, bool shift_right);

}  // namespace oa4::viewer
