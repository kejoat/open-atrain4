#include "game_ui.hpp"

#include <cctype>
#include <exception>
#include <format>
#include <stdexcept>

#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"

namespace oa4::viewer {

const formats::IndexedImage* GamePictures::picture(std::string_view name) {
    const std::string key = to_upper(name);
    if (const auto it = cache_.find(key); it != cache_.end()) {
        return &it->second;
    }
    const AssetFile* file = data_.find(key);
    if (file == nullptr) {
        return nullptr;
    }
    try {
        return &(cache_[key] = load_image(*file).image);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("viewer", "picture {} failed to load: {}", key, e.what());
        return nullptr;
    }
}

std::vector<std::uint8_t> GamePictures::data_file(std::string_view name) {
    const AssetFile* file = data_.find(to_upper(name));
    if (file == nullptr) {
        OA4_LOG_WARN("viewer", "data file {} is not in the data folder", name);
        return {};
    }
    try {
        const formats::FileSource src(file->path);
        return src.read_vector(0, static_cast<std::size_t>(src.size()));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("viewer", "data file {} failed to load: {}", file->path.string(), e.what());
        return {};
    }
}

const AssetFile& need_file(const DataSet& data, std::string_view name) {
    const AssetFile* f = data.find(name);
    if (f == nullptr) {
        throw std::runtime_error(std::format("{} is not in the data folder {}", name, data.root().string()));
    }
    return *f;
}

GameUiData::GameUiData(const DataSet& data) : cache(data), fmt(load_fmt(need_file(data, "A4.FMT"))), pictures(data) {
    for (const char* n : {"ASC16L.M16", "ASC16S.M16", "ASC08L.M08", "ASC08S.M08"}) {
        if (cache.font(n) == nullptr) {
            throw std::runtime_error(std::format("font {} could not be loaded from {}", n, data.root().string()));
        }
    }
    fonts = {cache.font("ASC16L.M16"), cache.font("ASC16S.M16"), cache.font("ASC08L.M08"), cache.font("ASC08S.M08")};
}

ui::KeyInput translate_key(const platform::KeyEvent& k, bool shift_left, bool shift_right) {
    using ui::Key;
    ui::KeyInput out;
    out.shift_left = shift_left;
    out.shift_right = shift_right;
    out.ctrl = (k.mods & platform::mods::ctrl) != 0;
    out.alt = (k.mods & platform::mods::alt) != 0;
    switch (k.keycode) {
        case platform::keys::escape:
            out.key = Key::escape;
            break;
        case platform::keys::enter:
            out.key = Key::enter;
            break;
        case platform::keys::f1:
            out.key = Key::f1;
            break;
        case platform::keys::f11:
            out.key = Key::f11;
            break;
        case 0x08:
            out.key = Key::backspace;
            break;
        case 0x7F:
            out.key = Key::del;
            break;
        case 0x40000049:
            out.key = Key::insert;
            break;
        case 0x4000004A:
            out.key = Key::home;
            break;
        case 0x4000004B:
            out.key = Key::page_up;
            break;
        case 0x4000004D:
            out.key = Key::end;
            break;
        case 0x4000004E:
            out.key = Key::page_down;
            break;
        case 0x4000004F:
            out.key = Key::right;
            break;
        case 0x40000050:
            out.key = Key::left;
            break;
        case 0x40000051:
            out.key = Key::down;
            break;
        case 0x40000052:
            out.key = Key::up;
            break;
        default:
            if (k.keycode >= platform::keys::f_first && k.keycode <= platform::keys::f_last) {
                out.key = Key::function;  // F1 and F11 are matched above
                out.ch = static_cast<char>(k.keycode - platform::keys::f_first + 1);
            } else if (k.keycode >= 0x20 && k.keycode < 0x7F) {
                out.key = Key::character;
                out.ch = static_cast<char>(std::tolower(static_cast<int>(k.keycode)));
            }
            break;
    }
    return out;
}

}  // namespace oa4::viewer
