#pragma once
// Sound and music of the game (docs/spec/ui.md 18, package G12), without SDL: the executable hands in an AudioSink
// (two streams on the platform audio output, src/app/src/audio/platform_sink.hpp); tests use a fake.
//
//  - Clips: the edition's .VOC files and the message-box voices 1nnd.CD (Creative Voice), looked up by name.
//  - Music: the imported CD tracks (editions/<id>/audio/trackNN.flac, docs/installer.md); music number n is CD track
//    n + 1. MusicDirector holds the original's selection rules (season, weekend, Christmas, holidays, Spielinfo,
//    game end, the speed > 61 rule); SoundBoard decodes the track in the background and loops it.
//  - AdLib music (English floppy edition, issue #279, docs/spec/formats/adlib-music.md): without a CD track (and
//    without a mod track) the edition's NW<n>.ADD file plays instead, synthesised live (formats::AdlibPlayer) and
//    queued on the music channel; music numbers 5, 6, 7 and 10 play once, the others loop.
//  - Music source (#289, #379, Settings::music_source): automatic = a mod's track, else ONE source for the session, the
//    imported edition's own (CD audio when CD tracks are imported, else AdLib); a number that source lacks stays
//    silent, never another source. CD, AdLib or mod force one source (a number it lacks falls back to automatic). A
//    one-shot AdLib song (5, 6, 7, 10) is followed by the season track. A Classic run never plays a mod's music.
//    source_available() tells which choices the Optionen button may offer.
//  - Missing data (no tracks, no clip, no audio device) is logged once and stays silent; the game never stops for it.
//  - Volumes 0..100 (Settings::music_volume / effects_volume); 0 = off (the original's "digital sound off").
//  - Mods (issue #26, ModSounds): a clip or voice of a cosmetic mod replaces the original and is normalised to the
//    original's loudness (RMS; content::kDefaultTargetRms when there is none); a mod's music track replaces the CD
//    track and is normalised to kDefaultTargetRms. A broken mod track is logged and the CD track plays. A new mod
//    selection (ModSounds::sound_generation) drops every decoded sound and restarts the playing music.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/audio/music_source.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/formats/adlib_music.hpp"
#include "oa4/formats/voc.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::viewer {
class DataSet;
}

namespace oa4::app::audio {

// Clip names of ui.md 18.1.
namespace clip {
inline constexpr std::string_view turn_page = "TURNPAGE.VOC";   // UMSATZ, BERICHT, FILIALEN, WACHSTUM (1177:05c0)
inline constexpr std::string_view stock = "STOCK.VOC";          // Börse opened (518d:02c2)
inline constexpr std::string_view enter_bank = "ENTRBANK.VOC";  // bank opened (58ff:0060)
inline constexpr std::string_view news = "NEWS.VOC";            // news picture show (2767:0424, 2767:0b33)
}  // namespace clip

// Music numbers of ui.md 18.2 (music_play(n), CD track n + 1). 1..4 = season + 1.
namespace music {
inline constexpr int off = 0;
inline constexpr int christmas = 6;  // 25 December 8:00
inline constexpr int spielinfo = 7;
inline constexpr int holiday = 8;  // calendar_day_type 2 at 0:00
inline constexpr int game_end = 10;
inline constexpr int weekend = 11;     // Friday 19:00
inline constexpr int max_number = 12;  // CD tracks 2..13
inline constexpr int fast_speed = 61;  // speed above this drops 6, 8, 9, 11, the weekend and the holiday-end triggers
}  // namespace music

// Where the player's sound data lies: clips by upper-case file name, music tracks by music number.
struct SoundLibrary {
    std::map<std::string, std::filesystem::path, std::less<>> clips;
    std::map<int, std::filesystem::path> tracks;
    std::map<int, std::filesystem::path> adlib;  // NW<n>.ADD of the floppy edition by music number n

    // The .VOC / .CD Voice files of the data set (first one per name) and the trackNN.flac files of the first edition
    // that has any (one consistent set of CD tracks).
    [[nodiscard]] static SoundLibrary from_data_set(const viewer::DataSet& data);
    // Upper-cases `name`; nullptr when the clip is not there.
    [[nodiscard]] const std::filesystem::path* find_clip(std::string_view name) const;
    [[nodiscard]] const std::filesystem::path* find_track(int number) const;
    [[nodiscard]] const std::filesystem::path* find_adlib(int number) const;
};

// Sounds of the enabled cosmetic mods (app::GameArt; tests use fakes).
class ModSounds {
public:
    ModSounds() = default;
    ModSounds(const ModSounds&) = delete;
    ModSounds& operator=(const ModSounds&) = delete;
    ModSounds(ModSounds&&) = delete;
    ModSounds& operator=(ModSounds&&) = delete;
    virtual ~ModSounds() = default;

    // Changes whenever the mod selection changed.
    [[nodiscard]] virtual std::uint64_t sound_generation() const noexcept = 0;
    // A mod's replacement of clip `name` (upper case), decoded and checked, not normalised; nullopt: the original.
    [[nodiscard]] virtual std::optional<formats::PcmSound> mod_clip(std::string_view name) = 0;
    // A mod's music file for music number `number` (read, not decoded); nullopt: the CD track.
    [[nodiscard]] virtual std::optional<content::MusicFile> mod_music(int number) = 0;
    // True when any music number has a mod track (the music source choice offers MOD only then).
    [[nodiscard]] virtual bool has_music() {
        for (int n = 1; n <= music::max_number; ++n) {
            if (mod_music(n)) {
                return true;
            }
        }
        return false;
    }
};

// Music number of a CD track file name "trackNN.flac" (any case): NN - 1, nullopt for other names or NN < 2.
[[nodiscard]] std::optional<int> music_number_of_track_file(std::string_view file_name);

// Music number of an AdLib file name "NWn.ADD" (any case): n in 1..max_number, nullopt for other names.
[[nodiscard]] std::optional<int> music_number_of_adlib_file(std::string_view file_name);

// What music_play did to the CD (4820:0196).
enum class MusicAction : std::uint8_t {
    none,   // nothing changed
    start,  // stop, then start current() from the beginning
    stop,   // stop; current() is 0
    hold,   // speed > 61 dropped the request after the stop: silent until the old track's end, then it replays
};

// The music selection of ui.md 18.2 as a pure state machine (DS:0x0E08 = current()). Clock rules are evaluated once
// per game hour by on_tick (the original checks them at the hour change). current() 0 is "music off" (MUSIK OHNE):
// then every request except a MUSIK button is ignored, so no clock trigger switches the music on again.
class MusicDirector {
public:
    // music_play(n) at game speed `speed` (4820:0196); nothing happens while the music is off and n != 0.
    MusicAction play(int n, int speed);
    // A MUSIK button of the options window (270c:014e): 1..4 set the number first, so they start even when the music
    // was off; 0 (OHNE) is music_play(0).
    MusicAction choose(int n, int speed);
    // A tick of the running game: when the hour changed since the last call, applies the clock triggers in the
    // original's order: end of the holiday music at 0:00 of the next day (1177:15d7), season change at 0:00 of
    // 1 March / July / October / December (1177:1723), holiday at 0:00 (1177:2590), Friday 19:00 weekend music,
    // Monday 0:00 end of the weekend music, 25 December 8:00, 26 December 0:00. Returns the last action that changed
    // something.
    MusicAction on_tick(const sim::GameState& state, int speed);
    // A game was started or loaded (55c5:17cb): with the music on, the season music starts; the clock rules restart
    // from `state`. With the music off (MUSIK OHNE) it stays off.
    MusicAction game_started(const sim::GameState& state, int speed, bool music_on = true);
    // Game end (1177:1bcd).
    MusicAction game_end(int speed) { return play(music::game_end, speed); }
    // Interruptions that restore the previous number afterwards (Spielinfo 7, news picture show and spoken numbers
    // 0). Nested calls keep the outermost number. restore() replays a saved number != 0 even after a stop (the
    // callers set DS:0x0E08 = 1 first, e.g. 2767:0baf); a saved 0 stays off.
    MusicAction interrupt(int n, int speed);
    MusicAction restore(int speed);
    // A one-shot AdLib song ended on its own: the season track resumes (not after the game-end music, not while an
    // interruption is open, not with the music off).
    MusicAction song_ended();
    // The track could not be started: the original sets DS:0x0E08 = 0.
    void start_failed() noexcept { current_ = 0; }
    // No game: forget the clock and the weekend flag.
    void reset() noexcept;
    // Calendar rules of the imported edition (#280, sim::CurrencyRules): the US CD has no New Year rest and requests
    // the holiday tune only at speed <= 61 (at a higher speed the German build's request stops the track first).
    void set_edition_rules(bool new_year_rest, bool holiday_slow_only) noexcept {
        new_year_rest_ = new_year_rest;
        holiday_slow_only_ = holiday_slow_only;
    }

    [[nodiscard]] int current() const noexcept { return current_; }
    [[nodiscard]] bool weekend_flag() const noexcept { return weekend_; }
    [[nodiscard]] bool holiday_flag() const noexcept { return holiday_; }

private:
    int current_ = 0;
    bool weekend_ = false;  // DS:0x2A88
    bool holiday_ = false;  // DS:0x2A86 != 0: today is a holiday, the season music returns at 0:00 of the next day
    bool new_year_rest_ = true;
    bool holiday_slow_only_ = false;
    std::optional<int> saved_;
    std::optional<std::uint32_t> last_hour_;  // packed date and hour of the last on_tick
    std::uint16_t last_season_ = 0;
    int season_ = 0;  // season music number (1..4) of the last state seen; 0 = no game yet
};

// Output of the sound board: two independent streams of signed 16-bit PCM.
enum class Channel : std::uint8_t { effects, music };

class AudioSink {
public:
    AudioSink() = default;
    AudioSink(const AudioSink&) = delete;
    AudioSink& operator=(const AudioSink&) = delete;
    AudioSink(AudioSink&&) = delete;
    AudioSink& operator=(AudioSink&&) = delete;
    virtual ~AudioSink() = default;

    // Replaces whatever the channel still has queued.
    virtual void play(Channel channel, std::span<const std::int16_t> samples, std::uint32_t rate,
                      std::uint16_t channels) = 0;
    // Appends samples in the channel's current format.
    virtual void queue(Channel channel, std::span<const std::int16_t> samples) = 0;
    virtual void stop(Channel channel) = 0;
    // Samples (all channels) not yet played.
    [[nodiscard]] virtual std::size_t queued_samples(Channel channel) const = 0;
    // 0.0 = silent, 1.0 = unchanged.
    virtual void set_volume(Channel channel, float gain) = 0;
};

// What windows and the game flow may ask for (WindowContext::audio()).
class AudioService {
public:
    AudioService() = default;
    AudioService(const AudioService&) = delete;
    AudioService& operator=(const AudioService&) = delete;
    AudioService(AudioService&&) = delete;
    AudioService& operator=(AudioService&&) = delete;
    virtual ~AudioService() = default;

    // A digital sound clip by file name (clip::*); false when it is missing or effects are off.
    virtual bool play_clip(std::string_view name) = 0;
    // The options window's MUSIK buttons (MusicDirector::choose): 0 = OHNE, 1..4 the season tracks.
    virtual void play_music(int n) = 0;
    // Spielinfo (music::spielinfo) or the news picture show / spoken number (music::off) until restore_music().
    virtual void interrupt_music(int n) = 0;
    virtual void restore_music() = 0;
    // speak_number (4c42:043a): DIGIT0..9.VOC one after the other with the music stopped; restored afterwards.
    virtual void speak_number(std::uint32_t value) = 0;
    // Esc during a clip or a spoken number (voice_abort_check 1000:0000).
    virtual void stop_clips() = 0;
    [[nodiscard]] virtual bool clip_playing() const = 0;
    // The music source choices the Optionen button may offer (#289); automatic is always there.
    [[nodiscard]] virtual bool source_available(MusicSource source) { return source == MusicSource::automatic; }
};

class SoundBoard final : public AudioService {
public:
    // `sink` may be null (no audio device): everything is tracked but stays silent.
    SoundBoard(SoundLibrary library, AudioSink* sink);
    SoundBoard(const SoundBoard&) = delete;
    SoundBoard& operator=(const SoundBoard&) = delete;
    SoundBoard(SoundBoard&&) = delete;
    SoundBoard& operator=(SoundBoard&&) = delete;
    ~SoundBoard() override;

    // Volumes 0..100 (clamped); music 0 stops the music, effects 0 mutes clips and voices.
    void set_volumes(int music_volume, int effects_volume);
    // Game speed (Spieltakt) for the speed > 61 rule.
    void set_speed(int speed) noexcept { speed_ = speed; }
    // The imported edition's calendar rules (MusicDirector::set_edition_rules).
    void set_edition_rules(bool new_year_rest, bool holiday_slow_only) noexcept {
        director_.set_edition_rules(new_year_rest, holiday_slow_only);
    }
    // Sounds of the cosmetic mods (null: none); must outlive the board.
    void set_mod_sounds(ModSounds* mods);
    // The music source choice (#289); `classic` = a Classic run. A change restarts the playing music.
    void set_music_source(MusicSource source, bool classic);
    [[nodiscard]] MusicSource music_source() const noexcept { return source_; }
    // Whether `source` has music to play: CD tracks imported, an AdLib song imported, a mod with music. automatic
    // always.
    [[nodiscard]] bool source_available(MusicSource source) override;
    // Where the music plays from now (the choice after the availability and Classic rules): never automatic.
    [[nodiscard]] MusicSource effective_source(int number);

    // Game flow hooks.
    void on_tick(const sim::GameState& state);
    // `music_on`: the MUSIK option is not OHNE.
    void game_started(const sim::GameState& state, bool music_on = true);
    void game_end();
    // Title screen: the music stops unless the game-end music plays.
    void title_screen();
    // Once per frame: loops the music, finishes background decoding, runs the spoken-number queue.
    void update(std::int64_t elapsed_us);
    // Message-box voice (ui.md 3 step 8) for ui::TitleFlow::voice.
    [[nodiscard]] ui::VoiceHooks voice_hooks();
    // The sound of a MUX video on the effects channel at the effects volume (silent at 0, like the original's /C);
    // replaces a playing clip. stop_video_sound() ends it early (skipped video).
    void play_video_sound(const formats::PcmSound& sound);
    void stop_video_sound();

    // AudioService.
    bool play_clip(std::string_view name) override;
    void play_music(int n) override;
    void interrupt_music(int n) override;
    void restore_music() override;
    void speak_number(std::uint32_t value) override;
    void stop_clips() override;
    [[nodiscard]] bool clip_playing() const override;

    [[nodiscard]] const MusicDirector& director() const noexcept { return director_; }
    // Music number whose track is queued on the sink (0 = none).
    [[nodiscard]] int playing_track() const noexcept { return playing_; }
    // Tests: blocks until a background decode finished and was applied.
    void wait_for_music();

private:
    void apply(MusicAction action);
    void start_track(int n);
    bool start_adlib(int n);
    void top_up_adlib();
    void stop_music_output();
    [[nodiscard]] const formats::PcmSound* load_clip(std::string_view name);
    [[nodiscard]] bool music_audible() const noexcept { return sink_ != nullptr && music_volume_ > 0; }
    [[nodiscard]] bool effects_audible() const noexcept { return sink_ != nullptr && effects_volume_ > 0; }

    struct Decoded {
        int number = 0;
        std::uint64_t generation = 0;   // mod generation it was decoded for
        std::uint64_t epoch = 0;        // music source epoch it was decoded for
        std::vector<std::int16_t> pcm;  // 44.1 kHz stereo
        std::string error;
        std::string mod_source;   // the mod file played, empty for the CD track
        std::string mod_problem;  // why the mod file was not used (the CD track was decoded instead)
        double gain = 1.0;        // loudness normalisation of the mod file
    };
    void check_mod_generation();

    SoundLibrary library_;
    AudioSink* sink_;
    ModSounds* mod_sounds_ = nullptr;
    std::uint64_t mod_generation_ = 0;
    MusicSource source_ = MusicSource::automatic;
    bool classic_ = false;
    std::uint64_t source_epoch_ = 0;  // counts music source changes; a decode of an older one is dropped
    MusicDirector director_;
    int speed_ = 0;
    int music_volume_ = 100;
    int effects_volume_ = 100;

    std::map<std::string, formats::PcmSound, std::less<>> clip_cache_;
    std::set<std::string, std::less<>> missing_clips_;  // logged once
    std::set<int> bad_tracks_;                          // missing or undecodable, logged once
    std::string frame_clip_;                            // dedupe: a clip asked twice in one frame plays once
    std::vector<std::string> speech_;                   // spoken digits still to play
    bool speech_restore_ = false;                       // a spoken number runs; the music returns after it
    bool voice_ = false;                                // the effects channel plays a message voice

    int playing_ = 0;                              // music number queued on the sink
    int track_number_ = 0;                         // music number of track_
    std::vector<std::int16_t> track_;              // decoded PCM of track_number_ (kept for restarts)
    std::unique_ptr<formats::AdlibPlayer> adlib_;  // the AdLib song that plays (music number playing_), if any
    std::future<Decoded> decoding_;
    int decoding_number_ = 0;
    std::int64_t hold_us_ = -1;  // speed > 61 hold: time until the old track replays (-1 = no hold)
};

}  // namespace oa4::app::audio
