// Sound board and music director (docs/spec/ui.md 18, package G12). See sound_board.hpp.
#include "oa4/app/audio/sound_board.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <exception>
#include <fstream>
#include <iterator>
#include <utility>

#include "data_set.hpp"  // oa4::viewer::DataSet
#include "oa4/content/flac.hpp"
#include "oa4/content/sound_file.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/sim/clock.hpp"

namespace oa4::app::audio {
namespace {

constexpr std::uint32_t kCdRate = 44100;
constexpr std::uint16_t kCdChannels = 2;
// The music channel is topped up with the next loop while less than this is queued (2 s of CD audio).
constexpr std::size_t kMusicLowWater = std::size_t{kCdRate} * kCdChannels * 2;
// AdLib music is synthesised in chunks of this many frames (at most kAdlibChunksPerUpdate per update call).
constexpr std::size_t kAdlibChunkFrames = 4096;
constexpr int kAdlibChunksPerUpdate = 4;

std::string upper(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

// Year, month, day and hour in one number (changes exactly when the game hour changes).
std::uint32_t pack_hour(const sim::GameState& s) noexcept {
    return (static_cast<std::uint32_t>(s.year) * 100U + s.month) * 10000U + static_cast<std::uint32_t>(s.day) * 100U +
           s.hour;
}

int season_music(const sim::GameState& s) noexcept {
    return static_cast<int>(sim::clock::season_of_month(s.month)) + 1;
}

bool dropped_when_fast(int n) noexcept {
    return n == music::christmas || n == music::holiday || n == 9 || n == music::weekend;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + path.string());
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

// --- library ----------------------------------------------------------------------------------------------------

std::optional<int> music_number_of_adlib_file(std::string_view file_name) {
    const std::string name = upper(file_name);
    if (name.size() < 7 || !name.starts_with("NW") || !name.ends_with(".ADD")) {
        return std::nullopt;
    }
    const std::string digits = name.substr(2, name.size() - 6);
    if (digits.empty() || digits.size() > 2 ||
        !std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; })) {
        return std::nullopt;
    }
    const int n = std::stoi(digits);
    return n >= 1 && n <= music::max_number ? std::optional<int>{n} : std::nullopt;
}

std::optional<int> music_number_of_track_file(std::string_view file_name) {
    const std::string u = upper(file_name);
    constexpr std::string_view prefix = "TRACK";
    constexpr std::string_view suffix = ".FLAC";
    if (u.size() <= prefix.size() + suffix.size() || !u.starts_with(prefix) || !u.ends_with(suffix)) {
        return std::nullopt;
    }
    const std::string_view digits = std::string_view{u}.substr(prefix.size(), u.size() - prefix.size() - suffix.size());
    if (digits.size() > 3 || !std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; })) {
        return std::nullopt;
    }
    int track = 0;
    for (const char c : digits) {
        track = track * 10 + (c - '0');
    }
    return track >= 2 ? std::optional<int>{track - 1} : std::nullopt;
}

SoundLibrary SoundLibrary::from_data_set(const viewer::DataSet& data) {
    SoundLibrary lib;
    std::optional<std::string> music_edition;
    for (const viewer::AssetFile& f : data.files()) {
        if (f.kind == viewer::AssetKind::sound_voc) {
            lib.clips.emplace(f.key, f.path);  // the first one of a name wins
        } else if (f.kind == viewer::AssetKind::other) {
            if (const std::optional<int> n = music_number_of_adlib_file(f.name)) {
                lib.adlib.emplace(*n, f.path);
            }
        } else if (f.kind == viewer::AssetKind::sound_flac) {
            const std::optional<int> n = music_number_of_track_file(f.name);
            if (!n) {
                continue;
            }
            if (!music_edition) {
                music_edition = f.edition;
            }
            if (f.edition == *music_edition) {
                lib.tracks.emplace(*n, f.path);
            }
        }
    }
    OA4_LOG_INFO("audio", "sound data: {} clips, {} music tracks{}, {} AdLib songs", lib.clips.size(),
                 lib.tracks.size(),
                 music_edition && !music_edition->empty() ? " (edition " + *music_edition + ")" : std::string{},
                 lib.adlib.size());
    if (lib.tracks.empty() && lib.adlib.empty()) {
        OA4_LOG_INFO("audio", "no CD-audio tracks in {} (import a CD edition with audio): the game plays no music",
                     data.root().string());
    }
    return lib;
}

const std::filesystem::path* SoundLibrary::find_clip(std::string_view name) const {
    const auto it = clips.find(upper(name));
    return it != clips.end() ? &it->second : nullptr;
}

const std::filesystem::path* SoundLibrary::find_adlib(int number) const {
    const auto it = adlib.find(number);
    return it != adlib.end() ? &it->second : nullptr;
}

const std::filesystem::path* SoundLibrary::find_track(int number) const {
    const auto it = tracks.find(number);
    return it != tracks.end() ? &it->second : nullptr;
}

// --- music director ---------------------------------------------------------------------------------------------

MusicAction MusicDirector::play(int n, int speed) {
    if (n < 0 || n > music::max_number) {
        OA4_LOG_WARN("audio", "music_play({}) out of range 0..{}; ignored", n, music::max_number);
        return MusicAction::none;
    }
    if (current_ == music::off) {
        if (n != music::off) {
            // 4820:019e: while the music is off (MUSIK OHNE) no trigger switches it on again.
            OA4_LOG_TRACE("audio", "music {} ignored: the music is off", n);
        }
        return MusicAction::none;
    }
    if (n == music::off) {
        current_ = music::off;
        return MusicAction::stop;
    }
    if (speed > music::fast_speed && dropped_when_fast(n)) {
        // 4820:0196: the CD is stopped first, then the request is dropped; DS:0x0E08 keeps the old number.
        OA4_LOG_DEBUG("audio", "music {} dropped at speed {} (> {}); {} replays at its end", n, speed,
                      music::fast_speed, current_);
        return MusicAction::hold;
    }
    current_ = n;
    return MusicAction::start;
}

MusicAction MusicDirector::choose(int n, int speed) {
    if (n > music::off && n <= music::max_number) {
        current_ = n;  // 270c:0159: the number is set before music_play, so the request passes the "off" check
    }
    return play(n, speed);
}

void MusicDirector::reset() noexcept {
    weekend_ = false;
    holiday_ = false;
    saved_.reset();
    last_hour_.reset();
}

MusicAction MusicDirector::game_started(const sim::GameState& state, int speed, bool music_on) {
    reset();
    last_hour_ = pack_hour(state);
    last_season_ = state.season;
    season_ = season_music(state);
    if (!music_on) {
        return play(music::off, speed);
    }
    return choose(season_music(state), speed);  // 55c5:17c6: DS:0x0E08 = season + 1, then music_play
}

MusicAction MusicDirector::on_tick(const sim::GameState& state, int speed) {
    const std::uint32_t now = pack_hour(state);
    if (!last_hour_) {
        last_hour_ = now;
        last_season_ = state.season;
        season_ = season_music(state);
        return MusicAction::none;
    }
    if (*last_hour_ == now) {
        return MusicAction::none;
    }
    last_hour_ = now;
    MusicAction result = MusicAction::none;
    const auto take = [&result](MusicAction a) {
        if (a != MusicAction::none) {
            result = a;
        }
    };
    const bool slow = speed <= music::fast_speed;
    const bool season_changed = state.season != last_season_;
    last_season_ = state.season;
    season_ = season_music(state);
    // sim_clock_advance: the new day, then the new month.
    if (state.hour == 0 && holiday_) {  // 1177:15b4: the day after a holiday
        holiday_ = false;
        if (slow) {
            take(play(season_music(state), speed));
        }
    }
    if (season_changed) {  // 1177:1723: at every speed, the current track is cut off at once
        OA4_LOG_DEBUG("audio", "season {} at {}-{:02}-{:02}: music {}", state.season, state.year, state.month,
                      state.day, season_music(state));
        take(play(season_music(state), speed));
    }
    // sim_hourly: the hour-0 job, then the weekday and date checks.
    if (state.hour == 0 && sim::clock::calendar_day_type(state, new_year_rest_) == 2) {  // 1177:2588
        holiday_ = true;
        if (slow || !holiday_slow_only_) {  // the US CD skips the request when fast (1178:255c)
            take(play(music::holiday, speed));
        }
    }
    if (slow && state.weekday == 4 && state.hour == 19) {  // 1177:196c
        weekend_ = true;
        take(play(music::weekend, speed));
    }
    if (weekend_ && state.weekday == 0 && state.hour == 0) {  // 1177:19a3
        weekend_ = false;
        take(play(season_music(state), speed));
    }
    if (state.month == 12 && state.day == 25 && state.hour == 8) {  // 1177:19f3
        take(play(music::christmas, speed));
    }
    if (state.month == 12 && state.day == 26 && state.hour == 0) {  // 1177:1a1d
        take(play(season_music(state), speed));
    }
    return result;
}

MusicAction MusicDirector::interrupt(int n, int speed) {
    if (!saved_) {
        saved_ = current_;
    }
    return play(n, speed);
}

MusicAction MusicDirector::restore(int speed) {
    if (!saved_) {
        return MusicAction::none;
    }
    const int n = *std::exchange(saved_, std::nullopt);
    if (n == music::off) {
        return MusicAction::none;  // 2767:0ba5: nothing was playing before
    }
    // 2767:0baf, 4a2b:0308, 4c42:050c: DS:0x0E08 = 1 gets past the "off" check; it stays 1 when speed > 61 drops n.
    current_ = 1;
    return play(n, speed);
}

MusicAction MusicDirector::song_ended() {
    // A one-shot song (AdLib 5, 6, 7, 10) ran out: the season track returns (#379). Not after the game-end music, and
    // not while an interruption waits for its restore().
    if (current_ == music::off || saved_ || current_ == music::game_end || season_ == 0 || current_ == season_) {
        return MusicAction::none;
    }
    current_ = season_;
    return MusicAction::start;
}

// --- sound board ------------------------------------------------------------------------------------------------

SoundBoard::SoundBoard(SoundLibrary library, AudioSink* sink) : library_(std::move(library)), sink_(sink) {
    if (sink_ == nullptr) {
        OA4_LOG_INFO("audio", "no audio output: sound and music stay silent");
    }
}

SoundBoard::~SoundBoard() {
    if (decoding_.valid()) {
        decoding_.wait();
    }
}

void SoundBoard::set_mod_sounds(ModSounds* mods) {
    mod_sounds_ = mods;
    mod_generation_ = mods != nullptr ? mods->sound_generation() : 0;
    clip_cache_.clear();
    missing_clips_.clear();
}

void SoundBoard::set_music_source(MusicSource source, bool classic) {
    if (source == source_ && classic == classic_) {
        return;
    }
    source_ = source;
    classic_ = classic;
    ++source_epoch_;
    OA4_LOG_INFO("audio", "music source: {}{}", music_source_name(source), classic ? " (Classic)" : "");
    bad_tracks_.clear();
    track_.clear();
    track_number_ = 0;
    if (playing_ != 0) {
        start_track(director_.current());  // a decode still running for the old source is dropped in update()
    }
}

bool SoundBoard::source_available(MusicSource source) {
    switch (source) {
        case MusicSource::automatic:
            return true;
        case MusicSource::cd:
            return !library_.tracks.empty();
        case MusicSource::adlib:
            return !library_.adlib.empty();
        case MusicSource::mod:
            return !classic_ && mod_sounds_ != nullptr && mod_sounds_->has_music();
    }
    return false;
}

MusicSource SoundBoard::effective_source(int number) {
    const bool cd = library_.find_track(number) != nullptr;
    // automatic (#379): a mod's track, else ONE source for the whole session = the imported edition's own music (CD
    // audio when CD tracks are imported, else the floppy's AdLib songs). Never mixed per number: a number the source
    // lacks stays silent.
    const auto automatic = [&] {
        if (!classic_ && mod_sounds_ != nullptr && mod_sounds_->mod_music(number)) {
            return MusicSource::mod;
        }
        return library_.tracks.empty() ? MusicSource::adlib : MusicSource::cd;
    };
    switch (source_) {
        case MusicSource::cd:
            return cd ? MusicSource::cd : automatic();
        case MusicSource::adlib:
            return library_.find_adlib(number) != nullptr ? MusicSource::adlib : automatic();
        case MusicSource::mod:
            return !classic_ && mod_sounds_ != nullptr && mod_sounds_->mod_music(number) ? MusicSource::mod
                                                                                         : automatic();
        case MusicSource::automatic:
            break;
    }
    return automatic();
}

void SoundBoard::check_mod_generation() {
    if (mod_sounds_ == nullptr || mod_sounds_->sound_generation() == mod_generation_) {
        return;
    }
    mod_generation_ = mod_sounds_->sound_generation();
    OA4_LOG_INFO("audio", "mod selection changed: clips and music are loaded again");
    clip_cache_.clear();
    missing_clips_.clear();
    bad_tracks_.clear();
    track_.clear();
    track_number_ = 0;
    if (playing_ != 0) {
        start_track(director_.current());  // a decode still running for the old mods is dropped in update()
    }
}

void SoundBoard::set_volumes(int music_volume, int effects_volume) {
    const int mv = std::clamp(music_volume, 0, 100);
    const int ev = std::clamp(effects_volume, 0, 100);
    const bool music_was_on = music_volume_ > 0;
    music_volume_ = mv;
    effects_volume_ = ev;
    if (sink_ != nullptr) {
        sink_->set_volume(Channel::music, static_cast<float>(mv) / 100.0F);
        sink_->set_volume(Channel::effects, static_cast<float>(ev) / 100.0F);
    }
    if (ev == 0) {
        stop_clips();
    }
    if (mv == 0 && music_was_on) {
        stop_music_output();
    } else if (mv > 0 && !music_was_on && hold_us_ < 0) {
        start_track(director_.current());
    }
    OA4_LOG_DEBUG("audio", "volumes: music {}, effects {}", mv, ev);
}

void SoundBoard::on_tick(const sim::GameState& state) {
    apply(director_.on_tick(state, speed_));
}

void SoundBoard::game_started(const sim::GameState& state, bool music_on) {
    apply(director_.game_started(state, speed_, music_on));
}

void SoundBoard::game_end() {
    apply(director_.game_end(speed_));
}

void SoundBoard::title_screen() {
    // Every way back to the title ends here (#107, #109): effects and spoken numbers stop, the music is off unless
    // the game-end music plays (the original keeps it over the title), and no interrupt or hold is left behind.
    stop_clips();
    speech_restore_ = false;
    if (director_.current() != music::game_end) {
        static_cast<void>(director_.play(music::off, speed_));
        hold_us_ = -1;
        stop_music_output();
    }
    director_.reset();
}

void SoundBoard::play_music(int n) {
    apply(director_.choose(n, speed_));
}

void SoundBoard::interrupt_music(int n) {
    apply(director_.interrupt(n, speed_));
}

void SoundBoard::restore_music() {
    apply(director_.restore(speed_));
}

void SoundBoard::apply(MusicAction action) {
    switch (action) {
        case MusicAction::none:
            return;
        case MusicAction::start:
            start_track(director_.current());
            return;
        case MusicAction::stop:
            hold_us_ = -1;
            stop_music_output();
            return;
        case MusicAction::hold: {
            if (adlib_) {
                return;  // the floppy build drops the request before it stops the music: the old song plays on
            }
            // Silent until the old track would have ended (the DOS-clock end time of music_loop_check 4820:0214).
            std::size_t left = 0;
            if (playing_ != 0 && sink_ != nullptr && !track_.empty()) {
                left = sink_->queued_samples(Channel::music) % track_.size();
            }
            stop_music_output();
            hold_us_ = static_cast<std::int64_t>(left / kCdChannels) * 1'000'000 / kCdRate;
            return;
        }
    }
}

void SoundBoard::stop_music_output() {
    if (playing_ != 0 && sink_ != nullptr) {
        sink_->stop(Channel::music);
    }
    playing_ = 0;
    adlib_.reset();
}

void SoundBoard::start_track(int n) {
    hold_us_ = -1;
    stop_music_output();
    if (n == music::off || !music_audible()) {
        return;  // a later volume change starts director_.current()
    }
    if (n == track_number_ && !track_.empty()) {
        sink_->play(Channel::music, track_, kCdRate, kCdChannels);
        playing_ = n;
        OA4_LOG_DEBUG("audio", "music {} (CD track {}) restarted", n, n + 1);
        return;
    }
    if (decoding_.valid() && decoding_number_ == n) {
        return;  // update() starts it when the decode is done
    }
    const MusicSource src = effective_source(n);
    OA4_LOG_INFO("audio", "music {}: source {} (choice {}{}), speed {}", n, music_source_name(src),
                 music_source_name(source_), classic_ ? ", Classic" : "", speed_);
    if (src == MusicSource::adlib && start_adlib(n)) {
        return;
    }
    std::optional<content::MusicFile> mod = src == MusicSource::mod && mod_sounds_ != nullptr
                                                ? mod_sounds_->mod_music(n)
                                                : std::optional<content::MusicFile>{};
    // A mod's track that cannot be decoded falls back to the CD track (as before #289).
    const std::filesystem::path* path = library_.find_track(n);
    if (src == MusicSource::adlib) {
        path = nullptr;  // an AdLib song that is not there: silent, not a CD track the player did not choose
    }
    if (path == nullptr && !mod) {
        if (library_.tracks.empty()) {
            // No CD audio at all (standalone install, #301): from_data_set logged that once; stay quiet.
            OA4_LOG_DEBUG("audio", "music {}: no CD audio in the data folder; silent", n);
        } else if (bad_tracks_.insert(n).second) {
            OA4_LOG_INFO("audio", "music {}: the {} source has no track for it; silent (no fallback to another source)",
                         n, music_source_name(src));
        }
        director_.start_failed();
        return;
    }
    if (decoding_.valid()) {
        decoding_.wait();  // an older request; its result is dropped below
        static_cast<void>(decoding_.get());
    }
    OA4_LOG_INFO("audio", "music {} (CD track {}): decoding {}", n, n + 1,
                 mod ? mod->source.to_string() : path->string());
    decoding_number_ = n;
    std::optional<std::filesystem::path> cd = path != nullptr ? std::optional{*path} : std::nullopt;
    decoding_ = std::async(std::launch::async, [cd = std::move(cd), mod = std::move(mod), n, gen = mod_generation_,
                                                epoch = source_epoch_]() {
        Decoded d;
        d.number = n;
        d.generation = gen;
        d.epoch = epoch;
        if (mod) {
            try {
                const std::string label = mod->source.to_string();
                formats::PcmSound s = content::decode_sound_file(mod->bytes, mod->kind, label);
                if (const auto problem = content::check_sound(s)) {
                    throw std::runtime_error(*problem);
                }
                s = content::to_cd_format(s);
                d.gain = content::normalise_loudness(s, content::kDefaultTargetRms);
                d.pcm = std::move(s.samples);
                d.mod_source = label;
                return d;
            } catch (const std::exception& e) {
                d.mod_problem = std::string{e.what()} + " (" + mod->source.to_string() + ")";
            }
        }
        if (!cd) {
            d.error = "no CD track to fall back to";
            return d;
        }
        try {
            const std::vector<std::uint8_t> pcm = content::decode_flac(read_file(*cd));
            d.pcm.resize(pcm.size() / 2);
            for (std::size_t i = 0; i < d.pcm.size(); ++i) {  // 16-bit little endian
                d.pcm[i] = static_cast<std::int16_t>(static_cast<std::uint16_t>(pcm[2 * i]) |
                                                     static_cast<std::uint16_t>(pcm[2 * i + 1] << 8U));
            }
        } catch (const std::exception& e) {
            d.error = std::string{e.what()} + " (" + cd->string() + ")";
        }
        return d;
    });
}

bool SoundBoard::start_adlib(int n) {
    // A song that does not parse is logged once and the music stays silent (returns true: handled, nothing to fall
    // back to); false only when the file is not there at all.
    const std::filesystem::path* path = library_.find_adlib(n);
    if (path == nullptr || bad_tracks_.contains(n)) {
        return bad_tracks_.contains(n);
    }
    try {
        const std::vector<std::uint8_t> bytes = read_file(*path);
        formats::AdlibSong song = formats::parse_adlib_music(bytes, path->filename().string());
        // The floppy build's music_play (_.EXE 24b5c): 5, 6, 7 and 10 play once, every other number loops.
        const bool loop = !(n == 5 || n == 6 || n == 7 || n == 10);
        adlib_ = std::make_unique<formats::AdlibPlayer>(std::move(song), loop);
    } catch (const std::exception& e) {
        bad_tracks_.insert(n);
        OA4_LOG_WARN("audio", "music {}: cannot read AdLib song {}: {}; silent", n, path->string(), e.what());
        director_.start_failed();
        return true;
    }
    OA4_LOG_INFO("audio", "music {}: AdLib song {} ({})", n, path->filename().string(),
                 n == 5 || n == 6 || n == 7 || n == 10 ? "once" : "looping");
    std::vector<std::int16_t> first(kAdlibChunkFrames * 2);
    adlib_->render(first);
    sink_->play(Channel::music, first, formats::Opl2::kSampleRate, 2);
    playing_ = n;
    return true;
}

void SoundBoard::top_up_adlib() {
    if (!adlib_ || sink_ == nullptr || adlib_->finished()) {
        return;
    }
    std::vector<std::int16_t> chunk(kAdlibChunkFrames * 2);
    for (int i = 0; i < kAdlibChunksPerUpdate && sink_->queued_samples(Channel::music) < kMusicLowWater; ++i) {
        adlib_->render(chunk);
        sink_->queue(Channel::music, chunk);
    }
}

void SoundBoard::wait_for_music() {
    if (decoding_.valid()) {
        decoding_.wait();
    }
    update(0);
}

void SoundBoard::update(std::int64_t elapsed_us) {
    frame_clip_.clear();
    check_mod_generation();
    if (decoding_.valid() && decoding_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        Decoded d = decoding_.get();
        decoding_number_ = 0;
        if (!d.mod_problem.empty()) {
            OA4_LOG_WARN("mods", "music {}: the mod's track is not used: {}; the CD track plays", d.number,
                         log::untrusted(d.mod_problem, 400));
        }
        if (!d.mod_source.empty()) {
            OA4_LOG_INFO("mods", "music {}: {} (loudness gain {:.2f})", d.number, d.mod_source, d.gain);
        }
        if (d.generation != mod_generation_ || d.epoch != source_epoch_) {
            OA4_LOG_DEBUG("audio", "music {} decoded for an older mod selection or music source; dropped", d.number);
            if (director_.current() == d.number && playing_ == 0 && hold_us_ < 0) {
                start_track(d.number);
            }
        } else if (!d.error.empty() || d.pcm.empty()) {
            bad_tracks_.insert(d.number);
            OA4_LOG_WARN("audio", "music {}: cannot decode: {}; silent", d.number,
                         d.error.empty() ? std::string{"empty track"} : d.error);
            if (director_.current() == d.number) {
                director_.start_failed();
            }
        } else {
            track_ = std::move(d.pcm);
            track_number_ = d.number;
            OA4_LOG_DEBUG("audio", "music {} decoded: {:.1f} s", d.number,
                          static_cast<double>(track_.size()) / kCdChannels / kCdRate);
            if (director_.current() == d.number && playing_ == 0 && hold_us_ < 0 && music_audible()) {
                sink_->play(Channel::music, track_, kCdRate, kCdChannels);
                playing_ = d.number;
            }
        }
    }
    if (hold_us_ >= 0) {
        hold_us_ -= elapsed_us;
        if (hold_us_ <= 0) {
            hold_us_ = -1;
            start_track(director_.current());
        }
    }
    if (adlib_) {
        top_up_adlib();
        if (adlib_->finished() && playing_ != 0 && sink_ != nullptr && sink_->queued_samples(Channel::music) == 0) {
            OA4_LOG_INFO("audio", "music {}: the one-shot song ended; the season music resumes", playing_);
            apply(director_.song_ended());  // like the CD: the regular track returns
        }
    } else if (playing_ != 0 && sink_ != nullptr && sink_->queued_samples(Channel::music) < kMusicLowWater) {
        sink_->queue(Channel::music, track_);  // endless loop (music_loop_check 4820:0214)
    }
    if (speech_restore_ && sink_ != nullptr && sink_->queued_samples(Channel::effects) == 0) {
        if (!speech_.empty()) {
            const std::string next = std::move(speech_.front());
            speech_.erase(speech_.begin());
            static_cast<void>(play_clip(next));
        } else {
            speech_restore_ = false;
            restore_music();  // 4c42:0516
        }
    }
}

const formats::PcmSound* SoundBoard::load_clip(std::string_view name) {
    const std::string key = upper(name);
    if (const auto it = clip_cache_.find(key); it != clip_cache_.end()) {
        return &it->second;
    }
    if (missing_clips_.contains(key)) {
        return nullptr;
    }
    std::optional<formats::PcmSound> original;
    if (const std::filesystem::path* path = library_.find_clip(key); path != nullptr) {
        try {
            const formats::FileSource src(*path);
            formats::Voc voc = formats::read_voc(src);
            if (voc.sound.samples.empty() || voc.sound.sample_rate == 0) {
                throw std::runtime_error("no sound data");
            }
            original = std::move(voc.sound);
        } catch (const std::exception& e) {
            OA4_LOG_WARN("audio", "clip {} ({}) cannot be read: {}", key, path->string(), e.what());
        }
    }
    if (mod_sounds_ != nullptr) {
        if (std::optional<formats::PcmSound> mod = mod_sounds_->mod_clip(key)) {
            // As loud as the clip it replaces, so a mod's sound neither drowns nor vanishes in the original's mix.
            const double target = original ? content::measure_loudness(*original).rms : 0.0;
            const double gain = content::normalise_loudness(*mod, target > 0.0 ? target : content::kDefaultTargetRms);
            OA4_LOG_DEBUG("audio", "clip {} from a mod, loudness gain {:.2f}", key, gain);
            return &clip_cache_.insert_or_assign(key, std::move(*mod)).first->second;
        }
    }
    if (!original) {
        missing_clips_.insert(key);
        OA4_LOG_INFO("audio", "clip {} is not in the data folder or cannot be read; silent", key);
        return nullptr;
    }
    return &clip_cache_.emplace(key, std::move(*original)).first->second;
}

bool SoundBoard::play_clip(std::string_view name) {
    if (!effects_audible()) {
        return false;
    }
    const std::string key = upper(name);
    if (key == frame_clip_) {
        return true;  // the same clip from two hooks of one action (e.g. the window and the game flow)
    }
    const formats::PcmSound* sound = load_clip(key);
    if (sound == nullptr) {
        return false;
    }
    sink_->play(Channel::effects, sound->samples, sound->sample_rate, sound->channels);
    frame_clip_ = key;
    voice_ = false;
    OA4_LOG_DEBUG("audio", "clip {}", key);
    return true;
}

void SoundBoard::speak_number(std::uint32_t value) {
    if (!effects_audible()) {
        return;
    }
    std::vector<std::string> digits;
    for (const char c : std::to_string(value)) {
        digits.push_back(std::string{"DIGIT"} + c + ".VOC");
    }
    if (!speech_restore_) {
        interrupt_music(music::off);
    }
    speech_ = std::move(digits);
    speech_restore_ = true;
    sink_->stop(Channel::effects);
    update(0);  // starts the first digit
}

void SoundBoard::stop_clips() {
    speech_.clear();
    voice_ = false;
    if (sink_ != nullptr) {
        sink_->stop(Channel::effects);
    }
}

bool SoundBoard::clip_playing() const {
    return sink_ != nullptr && (sink_->queued_samples(Channel::effects) > 0 || !speech_.empty());
}

void SoundBoard::play_video_sound(const formats::PcmSound& sound) {
    if (!effects_audible() || sound.samples.empty() || sound.sample_rate == 0) {
        return;
    }
    stop_clips();
    sink_->play(Channel::effects, sound.samples, sound.sample_rate, sound.channels);
    OA4_LOG_DEBUG("audio", "video sound: {} samples at {} Hz", sound.samples.size(), sound.sample_rate);
}

void SoundBoard::stop_video_sound() {
    stop_clips();
}

ui::VoiceHooks SoundBoard::voice_hooks() {
    ui::VoiceHooks h;
    h.start = [this](const std::string& name) { voice_ = play_clip(name); };
    h.playing = [this] { return voice_ && clip_playing(); };
    h.stop = [this] { stop_clips(); };
    return h;
}

}  // namespace oa4::app::audio
