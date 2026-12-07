#include "oa4/app/video_player.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <utility>

#include "oa4/app/audio/sound_board.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"

namespace oa4::app {

namespace {

// Mode 13h (320x200) filled the 4:3 monitor: shown at 640x480 on the Classic canvas.
constexpr render::Size kStretchedLowRes{640, 480};
// Modern: every row and column exactly doubled; the presentation stretches the rows to 4:3 (focus view, #95).
constexpr render::Size kDoubledLowRes{640, 400};

std::string upper(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

std::optional<std::string> read_text(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

}  // namespace

std::vector<VideoListName> video_list_names(VideoEvent event, bool german_dub) {
    // __.EXE: /VO (English original voices) picks the lists without P, else the dubbed P lists.
    const auto pick = [german_dub](const char* english, const char* dub) {
        return german_dub ? VideoListName{dub, english} : VideoListName{english, ""};
    };
    switch (event) {
        case VideoEvent::intro:
            // ACCRED.EXE runs between the two lists (__.EXE: "%c:ACCRED" after MUXS1).
            {
                VideoListName second = pick("MUXS2H.CFG", "MUXS2HP.CFG");
                second.form_before = true;
                return {{"MUXS1.CFG", "", false}, second};
            }
        case VideoEvent::game_lost:
            return {pick("MUXSLOSH.CFG", "MUXSLHP.CFG")};
        case VideoEvent::game_won:
            return {pick("MUXSWINH.CFG", "MUXSWHP.CFG")};
    }
    return {};
}

std::vector<std::string> parse_video_list(std::string_view text) {
    std::vector<std::string> names;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find_first_of("\r\n", pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())) != 0) {
            line.remove_prefix(1);
        }
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0) {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            names.push_back(upper(line));
        }
        pos = end + 1;
    }
    return names;
}

namespace {

// The existing videos of one launcher list; nullopt (logged) when the list is missing or unreadable.
std::optional<std::vector<std::filesystem::path>> resolve_list(const VideoListName& name, const FindMediaFile& find) {
    std::optional<std::filesystem::path> cfg = find(name.file);
    if (!cfg && !name.fallback.empty()) {
        OA4_LOG_INFO("video", "{} not in the data folder; using {}", name.file, name.fallback);
        cfg = find(name.fallback);
    }
    if (!cfg) {
        OA4_LOG_INFO("video", "video list {} not in the data folder (an edition without videos?); skipped", name.file);
        return std::nullopt;
    }
    const std::optional<std::string> text = read_text(*cfg);
    if (!text) {
        OA4_LOG_WARN("video", "video list {} cannot be read; skipped", cfg->string());
        return std::nullopt;
    }
    std::vector<std::filesystem::path> files;
    for (const std::string& video : parse_video_list(*text)) {
        if (std::optional<std::filesystem::path> path = find(video)) {
            files.push_back(std::move(*path));
        } else {
            OA4_LOG_WARN("video", "{} names {}, which is not in the data folder; skipped", cfg->string(), video);
        }
    }
    if (files.empty()) {
        return std::nullopt;
    }
    return files;
}

}  // namespace

std::vector<std::vector<std::filesystem::path>> resolve_videos(VideoEvent event, bool german_dub,
                                                               const FindMediaFile& find) {
    std::vector<std::vector<std::filesystem::path>> lists;
    if (!find) {
        return lists;
    }
    for (const VideoListName& name : video_list_names(event, german_dub)) {
        if (auto files = resolve_list(name, find)) {
            lists.push_back(std::move(*files));
        }
    }
    return lists;
}

std::vector<VideoStage> resolve_stages(VideoEvent event, bool german_dub, const FindMediaFile& find) {
    std::vector<VideoStage> stages;
    if (!find) {
        return stages;
    }
    for (const VideoListName& name : video_list_names(event, german_dub)) {
        if (name.form_before) {
            stages.push_back({.form = true, .videos = {}});
        }
        if (auto files = resolve_list(name, find)) {
            stages.push_back({.form = false, .videos = std::move(*files)});
        }
    }
    return stages;
}

VideoPlayer::VideoPlayer(std::vector<std::vector<std::filesystem::path>> lists) : lists_(std::move(lists)) {}

bool VideoPlayer::finished() const noexcept {
    return !decoder_ && list_ >= lists_.size();
}

const formats::Palette& VideoPlayer::palette() const noexcept {
    return decoder_ && decoder_->frame() >= 0 ? decoder_->palette() : black_;
}

std::string VideoPlayer::current_name() const {
    return file_ ? file_->name : std::string{};
}

int VideoPlayer::current_frame() const noexcept {
    return decoder_ ? decoder_->frame() : -1;
}

bool VideoPlayer::start_next(audio::SoundBoard* audio) {
    while (list_ < lists_.size()) {
        if (item_ >= lists_[list_].size()) {
            ++list_;
            item_ = 0;
            continue;
        }
        const std::filesystem::path& path = lists_[list_][item_++];
        try {
            auto file = std::make_unique<formats::MuxFile>(formats::read_mux(formats::FileSource(path)));
            auto decoder = std::make_unique<formats::MuxDecoder>(*file);
            const formats::PcmSound sound = formats::mux_audio(*file);
            const std::int64_t frames_us = static_cast<std::int64_t>(file->frame_count) * file->header.frame_us();
            const std::int64_t sound_us = sound.sample_rate == 0 ? 0
                                                                 : static_cast<std::int64_t>(sound.samples.size()) *
                                                                       1'000'000 / sound.sample_rate;
            duration_us_ = std::max(frames_us, sound_us);
            clock_us_ = 0;
            file_ = std::move(file);
            decoder_ = std::move(decoder);
            OA4_LOG_INFO("video", "playing {}: {}x{}, {} frames, {:.1f} s", path.string(), file_->header.width,
                         file_->header.height, file_->frame_count, static_cast<double>(duration_us_) / 1e6);
            if (audio != nullptr) {
                audio->play_video_sound(sound);
            }
            return true;
        } catch (const std::exception& e) {
            OA4_LOG_WARN("video", "{} cannot be played: {}; skipped", path.string(), e.what());
        }
    }
    return false;
}

void VideoPlayer::end_current(audio::SoundBoard* audio) {
    if (!decoder_) {
        return;
    }
    OA4_LOG_DEBUG("video", "{} ended at frame {}", file_->name, decoder_->frame());
    if (audio != nullptr) {
        audio->stop_video_sound();
    }
    decoder_.reset();
    file_.reset();
}

bool VideoPlayer::update(std::int64_t elapsed_us, audio::SoundBoard* audio) {
    if (!decoder_ && !start_next(audio)) {
        return false;
    }
    clock_us_ += std::max<std::int64_t>(elapsed_us, 0);
    // Frame k is due at k frame times; frames are decoded in order (each changes the previous picture).
    const std::int64_t due = clock_us_ / file_->header.frame_us();
    try {
        bool more = true;
        while (more && decoder_->frame() < due) {
            more = decoder_->next_frame();
        }
    } catch (const std::exception& e) {
        OA4_LOG_WARN("video", "{}: {}; the rest of the video is skipped", file_->name, e.what());
        end_current(audio);
        return update(0, audio);
    }
    if (clock_us_ >= duration_us_) {
        end_current(audio);
        return update(0, audio);
    }
    return true;
}

void VideoPlayer::skip_video(audio::SoundBoard* audio) {
    if (decoder_) {
        OA4_LOG_INFO("video", "{} skipped", file_->name);
    }
    end_current(audio);
}

void VideoPlayer::skip_list(audio::SoundBoard* audio) {
    if (list_ < lists_.size()) {
        OA4_LOG_INFO("video", "rest of video list {} skipped", list_ + 1);
        ++list_;
        item_ = 0;
    }
    end_current(audio);
}

render::Size VideoPlayer::frame_size() const noexcept {
    return file_ ? render::Size{file_->header.width, file_->header.height} : render::Size{};
}

render::Size VideoPlayer::drawn_size(render::Size frame, VideoStretch stretch) noexcept {
    if (frame.w == 320 && frame.h == 200) {
        return stretch == VideoStretch::canvas ? kStretchedLowRes : kDoubledLowRes;
    }
    return frame;
}

void VideoPlayer::draw(render::Framebuffer8& canvas, VideoStretch stretch) const {
    if (!decoder_ || decoder_->frame() < 0) {
        return;
    }
    const render::Size src{file_->header.width, file_->header.height};
    const render::Size dst = drawn_size(src, stretch);
    const std::int32_t x0 = (canvas.width() - dst.w) / 2;
    const std::int32_t y0 = (canvas.height() - dst.h) / 2;
    canvas.fill(0);
    const std::span<const std::uint8_t> px = decoder_->pixels();
    for (std::int32_t y = 0; y < dst.h; ++y) {
        const std::int32_t cy = y0 + y;
        if (cy < 0 || cy >= canvas.height()) {
            continue;
        }
        const std::span<const std::uint8_t> line =
            px.subspan(static_cast<std::size_t>(y * src.h / dst.h) * static_cast<std::size_t>(src.w),
                       static_cast<std::size_t>(src.w));
        std::span<std::uint8_t> out = canvas.row(cy);
        for (std::int32_t x = 0; x < dst.w; ++x) {
            const std::int32_t cx = x0 + x;
            if (cx >= 0 && cx < canvas.width()) {
                out[static_cast<std::size_t>(cx)] = line[static_cast<std::size_t>(x * src.w / dst.w)];
            }
        }
    }
}

}  // namespace oa4::app
