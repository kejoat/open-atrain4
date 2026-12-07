#pragma once
// The CD's MUX videos where the original's launcher plays them (docs/spec/formats/mux-video.md "Where the original
// plays them"): the intro before the title, the win and lose videos after a game end. Without SDL: GameApp feeds the
// time and the skip keys, the player draws into the 8-bit canvas, gives its own palette and plays the sound through
// the sound board (effects channel and volume).
//
// Lists: the launcher's MUXS*.CFG files of the data folder (one .mux name per line), so each edition plays its own
// videos (the US CD has other files and no dubbed lists). Missing lists, videos or unreadable files are logged and
// skipped; an edition without videos (floppy) plays nothing.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/formats/mux.hpp"
#include "oa4/render/framebuffer.hpp"

namespace oa4::app {

namespace audio {
class SoundBoard;
}

enum class VideoEvent : std::uint8_t { intro, game_lost, game_won };

// How a 320x200 (mode 13h) video reaches its 4:3 shape: on the canvas (Classic) or in the presentation (Modern).
enum class VideoStretch : std::uint8_t { canvas, presentation };

// One launcher list: `file`, or `fallback` when the data has no `file` (the English list for a missing dub).
struct VideoListName {
    std::string file;
    std::string fallback;
    bool form_before = false;  // the launcher runs ACCRED.EXE (the identification form) before this list
};

// The lists the launcher plays for an event in the 640x480 variant (the default without /LOW), German dub or
// English original voices.
[[nodiscard]] std::vector<VideoListName> video_list_names(VideoEvent event, bool german_dub);

// "credi_al.mux\r\nlogo_EU.mux\r\n" -> {"CREDI_AL.MUX", "LOGO_EU.MUX"}: one name per line, trimmed, upper case;
// empty lines are skipped.
[[nodiscard]] std::vector<std::string> parse_video_list(std::string_view text);

// Finds a file of the data folder by name (any case); nullopt when it is not there.
using FindMediaFile = std::function<std::optional<std::filesystem::path>(std::string_view name)>;

// The playlists for an event: one list of existing video files per launcher list (empty lists dropped).
[[nodiscard]] std::vector<std::vector<std::filesystem::path>> resolve_videos(VideoEvent event, bool german_dub,
                                                                             const FindMediaFile& find);

// One step of what the launcher plays for an event: a list of videos, or the identification form (no videos).
struct VideoStage {
    bool form = false;
    std::vector<std::filesystem::path> videos;
};
// The launcher's steps in order: for the intro MUXS1, the form, MUXS2; lists without videos are dropped, the form is
// always there (GameApp skips it when the form's data is missing).
[[nodiscard]] std::vector<VideoStage> resolve_stages(VideoEvent event, bool german_dub, const FindMediaFile& find);

class VideoPlayer {
public:
    // `lists`: as from resolve_videos. Nothing is loaded before the first update().
    explicit VideoPlayer(std::vector<std::vector<std::filesystem::path>> lists);

    // Advances by `elapsed_us`: starts the next video when needed (its sound through `audio`, may be null) and
    // decodes the frames that are due. Returns false once everything has played (or been skipped).
    bool update(std::int64_t elapsed_us, audio::SoundBoard* audio);
    // S / Space / Enter / left click: ends the current video, the list goes on.
    void skip_video(audio::SoundBoard* audio);
    // Esc / right click: ends the current video and the rest of its list (the next list still plays, like the
    // launcher, which starts NETMUX once per list).
    void skip_list(audio::SoundBoard* audio);

    [[nodiscard]] bool finished() const noexcept;
    // The current frame on `canvas`, centred; the rest of the canvas is index 0. 640x480 videos 1:1; 320x200 ones
    // stretched to 640x480 on the canvas (the 4:3 picture of mode 13h, rows repeated 2 or 3 times; Classic) or
    // doubled to 640x400 for a presentation that stretches the rows evenly (Modern's focus view, issue #95). Nothing
    // is drawn before the first frame.
    void draw(render::Framebuffer8& canvas, VideoStretch stretch = VideoStretch::canvas) const;
    // Size of the current video's frames ({} when none plays) and what draw() makes of a frame of that size.
    [[nodiscard]] render::Size frame_size() const noexcept;
    [[nodiscard]] static render::Size drawn_size(render::Size frame, VideoStretch stretch) noexcept;
    // The palette of the current frame (black before the first one).
    [[nodiscard]] const formats::Palette& palette() const noexcept;
    // Name of the current video (logs, tests); empty when none plays.
    [[nodiscard]] std::string current_name() const;
    [[nodiscard]] int current_frame() const noexcept;

private:
    bool start_next(audio::SoundBoard* audio);
    void end_current(audio::SoundBoard* audio);

    std::vector<std::vector<std::filesystem::path>> lists_;
    std::size_t list_ = 0;
    std::size_t item_ = 0;  // next video of lists_[list_]
    std::unique_ptr<formats::MuxFile> file_;
    std::unique_ptr<formats::MuxDecoder> decoder_;
    std::int64_t clock_us_ = 0;     // time since the current video started
    std::int64_t duration_us_ = 0;  // frames, or the sound when it is longer
    formats::Palette black_{};
};

}  // namespace oa4::app
