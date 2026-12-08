#pragma once
// Optionen "music source" (#289, Modern and Classic): where the game's music comes from when more than one source
// exists.
#include <cstdint>
#include <optional>
#include <string_view>

namespace oa4::app::audio {

// automatic = the priority of old: a mod's track, else the CD track, else the floppy edition's AdLib song (Classic: the
// imported edition's own music, mods are not played). The others force one source; a number that source lacks falls
// back to automatic.
enum class MusicSource : std::uint8_t { automatic, cd, adlib, mod };
inline constexpr int kMusicSources = 4;

// openA4.json "music_source" values.
[[nodiscard]] constexpr std::string_view music_source_name(MusicSource s) noexcept {
    switch (s) {
        case MusicSource::cd:
            return "cd";
        case MusicSource::adlib:
            return "adlib";
        case MusicSource::mod:
            return "mod";
        case MusicSource::automatic:
            break;
    }
    return "auto";
}
[[nodiscard]] constexpr std::optional<MusicSource> parse_music_source(std::string_view name) noexcept {
    for (int i = 0; i < kMusicSources; ++i) {
        const auto s = static_cast<MusicSource>(i);
        if (music_source_name(s) == name) {
            return s;
        }
    }
    return std::nullopt;
}

}  // namespace oa4::app::audio
