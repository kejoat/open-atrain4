// Sound and music (package G12, docs/spec/ui.md 18) on synthetic data: the music selection rules with dates, the
// clip and track lookup of a data folder, playback through a fake sink and the silent fallback without data.
#include "oa4/app/audio/sound_board.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../../test_tmp.hpp"
#include "data_set.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/sound_file.hpp"
#include "oa4/formats/wav.hpp"
#include "oa4/sim/clock.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4::app::audio;
using oa4::sim::GameState;

constexpr int kSlow = 40;
constexpr int kFast = 70;

GameState at(std::uint16_t month, std::uint16_t day, std::uint16_t hour, std::uint16_t weekday) {
    GameState s;
    s.year = 3;
    s.month = month;
    s.day = day;
    s.hour = hour;
    s.weekday = weekday;
    s.season = static_cast<std::uint16_t>(oa4::sim::clock::season_of_month(month));
    return s;
}

// Steps one game hour (non-leap calendar is enough for the tests).
void next_hour(GameState& s) {
    constexpr std::array<std::uint16_t, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (++s.hour < 24) {
        return;
    }
    s.hour = 0;
    s.weekday = static_cast<std::uint16_t>((s.weekday + 1) % 7);
    if (++s.day > kDays[s.month - 1U]) {
        s.day = 1;
        if (++s.month > 12) {
            s.month = 1;
            ++s.year;
        }
    }
    s.season = static_cast<std::uint16_t>(oa4::sim::clock::season_of_month(s.month));
}

struct FakeSink final : AudioSink {
    struct Call {
        Channel channel;
        std::string what;
        std::size_t samples = 0;
        std::uint32_t rate = 0;
        std::uint16_t channels = 0;
    };
    void play(Channel c, std::span<const std::int16_t> s, std::uint32_t rate, std::uint16_t ch) override {
        calls.push_back({c, "play", s.size(), rate, ch});
        queued[static_cast<std::size_t>(c)] = s.size();
        last[static_cast<std::size_t>(c)].assign(s.begin(), s.end());
    }
    void queue(Channel c, std::span<const std::int16_t> s) override {
        calls.push_back({c, "queue", s.size(), 0, 0});
        queued[static_cast<std::size_t>(c)] += s.size();
    }
    void stop(Channel c) override {
        calls.push_back({c, "stop", 0, 0, 0});
        queued[static_cast<std::size_t>(c)] = 0;
    }
    [[nodiscard]] std::size_t queued_samples(Channel c) const override { return queued[static_cast<std::size_t>(c)]; }
    void set_volume(Channel c, float g) override { gain[static_cast<std::size_t>(c)] = g; }

    [[nodiscard]] std::size_t count(Channel c, const std::string& what) const {
        std::size_t n = 0;
        for (const Call& call : calls) {
            n += call.channel == c && call.what == what ? 1U : 0U;
        }
        return n;
    }

    std::vector<Call> calls;
    std::array<std::size_t, 2> queued{};
    std::array<float, 2> gain{1.0F, 1.0F};
    std::array<std::vector<std::int16_t>, 2> last;  // samples of the last play() per channel
};

// A Creative Voice file with one 8-bit block of `n` samples at 1,000,000 / (256 - 0xA6) = 11111 Hz.
std::vector<std::uint8_t> make_voc(std::size_t n) {
    std::vector<std::uint8_t> v;
    const std::string sig = "Creative Voice File\x1A";
    v.insert(v.end(), sig.begin(), sig.end());
    v.insert(v.end(), {0x1A, 0x00, 0x0A, 0x01, 0x29, 0x11});
    const std::size_t len = n + 2;
    v.insert(v.end(), {0x01, static_cast<std::uint8_t>(len & 0xFFU), static_cast<std::uint8_t>((len >> 8U) & 0xFFU),
                       static_cast<std::uint8_t>(len >> 16U), 0xA6, 0x00});
    v.insert(v.end(), n, 0x90);
    v.push_back(0x00);
    return v;
}

void write(const fs::path& file, const std::vector<std::uint8_t>& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
}

// An imported data folder: edition "a" with clips and CD tracks 2 and 3, edition "b" with tracks 2 and 5.
fs::path make_data(const char* name) {
    const fs::path root = oa4::test::unique_root("oa4-audio-test") / name;
    fs::remove_all(root);
    const fs::path files = root / "editions" / "a" / "files" / "HD" / "INFOGRAM" / "A4";
    for (const char* clip : {"TURNPAGE.VOC", "STOCK.VOC", "DIGIT0.VOC", "DIGIT2.VOC", "DIGIT5.VOC", "11203.CD"}) {
        write(files / clip, make_voc(100));
    }
    write(files / "TIME.CD", std::vector<std::uint8_t>(288, 1));  // not a Voice file
    std::vector<std::uint8_t> pcm(std::size_t{4410} * 4);         // 0.1 s of CD audio
    for (std::size_t i = 0; i < pcm.size(); ++i) {
        pcm[i] = static_cast<std::uint8_t>(i * 7);
    }
    const std::vector<std::uint8_t> flac = oa4::content::encode_flac(pcm, 0);
    write(root / "editions" / "a" / "audio" / "track02.flac", flac);
    write(root / "editions" / "a" / "audio" / "track03.flac", flac);
    write(root / "editions" / "b" / "audio" / "track02.flac", flac);
    write(root / "editions" / "b" / "audio" / "track05.flac", flac);
    write(root / "editions" / "b" / "files" / "X.TXT", {1});
    return root;
}

}  // namespace

TEST_CASE("music_play: off, start, stop and the speed > 61 rule", "[app][audio]") {
    MusicDirector d;
    CHECK(d.play(0, kSlow) == MusicAction::none);
    CHECK(d.play(3, kSlow) == MusicAction::none);  // the music is off: music_play does nothing (4820:019e)
    CHECK(d.current() == 0);
    CHECK(d.choose(3, kSlow) == MusicAction::start);  // a MUSIK button sets the number first
    CHECK(d.current() == 3);
    // At speed > 61 the numbers 6, 8, 9 and 11 are dropped after the stop: the old number replays at its end.
    for (const int n : {6, 8, 9, 11}) {
        CHECK(d.play(n, kFast) == MusicAction::hold);
        CHECK(d.current() == 3);
    }
    CHECK(d.play(7, kFast) == MusicAction::start);
    CHECK(d.play(10, kFast) == MusicAction::start);
    CHECK(d.current() == 10);
    CHECK(d.play(0, kSlow) == MusicAction::stop);
    CHECK(d.current() == 0);
    CHECK(d.play(13, kSlow) == MusicAction::none);  // out of range
}

TEST_CASE("music: season at game start and season change", "[app][audio]") {
    MusicDirector d;
    CHECK(d.game_started(at(4, 1, 0, 1), kSlow) == MusicAction::start);
    CHECK(d.current() == 1);  // spring (season 0) -> 1
    GameState s = at(6, 30, 22, 3);
    CHECK(d.on_tick(s, kSlow) == MusicAction::none);
    next_hour(s);
    CHECK(d.on_tick(s, kSlow) == MusicAction::none);
    next_hour(s);  // 1 July 0:00: summer
    CHECK(d.on_tick(s, kSlow) == MusicAction::start);
    CHECK(d.current() == 2);
    CHECK(d.on_tick(s, kSlow) == MusicAction::none);  // same hour again

    // The season change has no speed rule (1177:1723; verified in DOSBox at speed 80, issue #201).
    MusicDirector fast;
    static_cast<void>(fast.game_started(at(9, 30, 23, 3), kFast));
    CHECK(fast.current() == 2);
    GameState f = at(9, 30, 23, 3);
    next_hour(f);  // 1 October: autumn
    CHECK(fast.on_tick(f, kFast) == MusicAction::start);
    CHECK(fast.current() == 3);
}

TEST_CASE("music: the season track starts at 0:00 of 1 March, July, October and December (#201)", "[app][audio]") {
    struct Boundary {
        std::uint16_t month;
        std::uint16_t last_day;
        int music;
    };
    // Month before the change, its last day, the new season's music (Mar-Jun 1, Jul-Sep 2, Oct-Nov 3, Dec-Feb 4).
    for (const Boundary b : {Boundary{2, 28, 1}, Boundary{6, 30, 2}, Boundary{9, 30, 3}, Boundary{11, 30, 4}}) {
        for (const int speed : {0, kSlow, kFast, 80}) {
            CAPTURE(b.month, speed);
            MusicDirector d;
            GameState s = at(b.month, b.last_day, 22, 2);  // a Wednesday: no weekend or holiday rule
            static_cast<void>(d.game_started(s, speed));
            const int before = d.current();
            next_hour(s);  // 23:00: no change yet
            CHECK(d.on_tick(s, speed) == MusicAction::none);
            CHECK(d.current() == before);
            next_hour(s);  // 0:00 of the 1st: the new season
            CHECK(d.on_tick(s, speed) == MusicAction::start);
            CHECK(d.current() == b.music);
            for (int h = 0; h < 30 * 24; ++h) {  // nothing else switches during the next month
                next_hour(s);
                static_cast<void>(d.on_tick(s, speed));
                if (s.weekday < 4) {
                    CHECK(d.current() == b.music);
                }
            }
        }
    }
    // The months in between never switch (May 31 -> June 1 is still spring).
    MusicDirector d;
    GameState s = at(5, 31, 23, 2);
    static_cast<void>(d.game_started(s, kSlow));
    next_hour(s);
    CHECK(d.on_tick(s, kSlow) == MusicAction::none);
    CHECK(d.current() == 1);
}

TEST_CASE("music: no switch while the music is off (MUSIK OHNE, #201)", "[app][audio]") {
    MusicDirector d;
    GameState s = at(6, 30, 23, 2);
    static_cast<void>(d.game_started(s, kSlow));
    CHECK(d.choose(music::off, kSlow) == MusicAction::stop);
    next_hour(s);  // 1 July: summer
    CHECK(d.on_tick(s, kSlow) == MusicAction::none);
    CHECK(d.current() == 0);
    // Friday 19:00, the following Monday, Christmas: all stay silent; the weekend flag is still kept (1177:1974).
    s = at(7, 4, 18, 4);
    static_cast<void>(d.on_tick(s, kSlow));
    next_hour(s);
    CHECK(d.on_tick(s, kSlow) == MusicAction::none);
    CHECK(d.weekend_flag());
    CHECK(d.current() == 0);
    CHECK(d.game_end(kSlow) == MusicAction::none);
    CHECK(d.interrupt(music::spielinfo, kSlow) == MusicAction::none);  // Spielinfo has no music either
    CHECK(d.restore(kSlow) == MusicAction::none);
    CHECK(d.current() == 0);
    // A season button switches it on again; the next season change follows.
    CHECK(d.choose(2, kSlow) == MusicAction::start);
    s = at(9, 30, 23, 2);
    static_cast<void>(d.on_tick(s, kSlow));
    next_hour(s);
    CHECK(d.on_tick(s, kSlow) == MusicAction::start);
    CHECK(d.current() == 3);

    // A game started or loaded with the music off stays silent across the season change.
    MusicDirector off;
    GameState o = at(11, 30, 23, 2);
    CHECK(off.game_started(o, kSlow, false) == MusicAction::none);
    next_hour(o);
    CHECK(off.on_tick(o, kSlow) == MusicAction::none);
    CHECK(off.current() == 0);
}

TEST_CASE("music: the season music returns the day after a holiday (#201)", "[app][audio]") {
    MusicDirector d;
    GameState s = at(4, 15, 23, 6);  // Sunday 15 April
    static_cast<void>(d.game_started(s, kSlow));
    next_hour(s);  // Easter-Monday window: holiday music
    CHECK(d.on_tick(s, kSlow) == MusicAction::start);
    CHECK(d.current() == music::holiday);
    CHECK(d.holiday_flag());
    for (int h = 0; h < 24; ++h) {
        next_hour(s);
        static_cast<void>(d.on_tick(s, kSlow));
    }
    CHECK(s.weekday == 1);
    CHECK(d.current() == 1);  // Tuesday 0:00 (1177:15d7)
    CHECK_FALSE(d.holiday_flag());

    // A holiday Monday after the weekend music: the holiday check runs first, then the Monday rule, so the season
    // music plays (1177:2590 before 1177:19a3).
    MusicDirector w;
    GameState f = at(4, 11, 18, 4);  // Friday 11 April
    static_cast<void>(w.game_started(f, kSlow));
    while (!(f.weekday == 0 && f.hour == 0)) {
        next_hour(f);
        static_cast<void>(w.on_tick(f, kSlow));
    }
    CHECK(f.day == 14);
    CHECK(w.current() == 1);
    CHECK(w.holiday_flag());
    CHECK_FALSE(w.weekend_flag());

    // At speed > 61 the holiday music is dropped and the next day does not restart the season music.
    MusicDirector fast;
    GameState g = at(4, 15, 23, 6);
    static_cast<void>(fast.game_started(g, kFast));
    next_hour(g);
    CHECK(fast.on_tick(g, kFast) == MusicAction::hold);
    CHECK(fast.current() == 1);
    for (int h = 0; h < 24; ++h) {
        next_hour(g);
        CHECK(fast.on_tick(g, kFast) == MusicAction::none);
    }
    CHECK_FALSE(fast.holiday_flag());
}

TEST_CASE("music: weekend Friday 19:00 = 11, back to the season on Monday 0:00", "[app][audio]") {
    MusicDirector d;
    GameState s = at(5, 9, 18, 4);  // Friday
    static_cast<void>(d.game_started(s, kSlow));
    next_hour(s);
    CHECK(d.on_tick(s, kSlow) == MusicAction::start);
    CHECK(d.current() == 11);
    CHECK(d.weekend_flag());
    while (!(s.weekday == 0 && s.hour == 0)) {
        next_hour(s);
        static_cast<void>(d.on_tick(s, kSlow));
        if (s.weekday != 0) {
            CHECK(d.current() == 11);
        }
    }
    CHECK(d.current() == 1);
    CHECK_FALSE(d.weekend_flag());

    // Not at speed > 61, and then the Monday keeps the season music running.
    MusicDirector fast;
    GameState f = at(5, 9, 18, 4);
    static_cast<void>(fast.game_started(f, kFast));
    next_hour(f);
    CHECK(fast.on_tick(f, kFast) == MusicAction::none);
    CHECK_FALSE(fast.weekend_flag());
}

TEST_CASE("music: Christmas, 26 December and holidays", "[app][audio]") {
    MusicDirector d;
    GameState s = at(12, 24, 23, 1);  // Tuesday 24 December
    static_cast<void>(d.game_started(s, kSlow));
    CHECK(d.current() == 4);  // winter
    next_hour(s);             // 25 December 0:00, a holiday (day type 2)
    CHECK(oa4::sim::clock::calendar_day_type(s) == 2);
    CHECK(d.on_tick(s, kSlow) == MusicAction::start);
    CHECK(d.current() == 8);
    for (int i = 0; i < 8; ++i) {
        next_hour(s);
        static_cast<void>(d.on_tick(s, kSlow));
    }
    CHECK(s.hour == 8);
    CHECK(d.current() == 6);  // the Christmas music at 8:00
    while (s.day != 26) {
        next_hour(s);
        static_cast<void>(d.on_tick(s, kSlow));
    }
    CHECK(d.current() == 4);  // 26 December 0:00: season again (day type 4, no holiday music)

    // Easter-Monday window (April 14..20): holiday music at 0:00 of the Monday.
    MusicDirector e;
    GameState m = at(4, 15, 23, 6);  // Sunday 15 April
    static_cast<void>(e.game_started(m, kSlow));
    next_hour(m);
    CHECK(m.weekday == 0);
    CHECK(e.on_tick(m, kSlow) == MusicAction::start);
    CHECK(e.current() == 8);

    // At speed > 61 the holiday and Christmas music are dropped.
    MusicDirector fast;
    GameState f = at(12, 24, 23, 1);
    static_cast<void>(fast.game_started(f, kFast));
    next_hour(f);
    CHECK(fast.on_tick(f, kFast) == MusicAction::hold);
    CHECK(fast.current() == 4);
}

TEST_CASE("music: a year of the clock never requests 9", "[app][audio]") {
    MusicDirector d;
    GameState s = at(4, 1, 0, 1);
    static_cast<void>(d.game_started(s, kSlow));
    for (int h = 0; h < 365 * 24; ++h) {
        next_hour(s);
        static_cast<void>(d.on_tick(s, kSlow));
        const int c = d.current();
        CHECK(((c >= 1 && c <= 4) || c == 6 || c == 8 || c == 11));
    }
}

TEST_CASE("music: Spielinfo and picture show interrupt and restore", "[app][audio]") {
    MusicDirector d;
    static_cast<void>(d.choose(3, kSlow));
    CHECK(d.interrupt(music::spielinfo, kSlow) == MusicAction::start);
    CHECK(d.current() == 7);
    CHECK(d.interrupt(music::off, kSlow) == MusicAction::stop);  // nested: the outer number is kept
    CHECK(d.restore(kSlow) == MusicAction::start);               // after the stop: DS:0x0E08 = 1, then music_play
    CHECK(d.current() == 3);
    CHECK(d.restore(kSlow) == MusicAction::none);
    CHECK(d.game_end(kSlow) == MusicAction::start);
    CHECK(d.current() == music::game_end);

    // Restoring the weekend music at speed > 61: dropped, DS:0x0E08 stays at the 1 the restore set.
    MusicDirector f;
    static_cast<void>(f.choose(music::weekend, kSlow));
    static_cast<void>(f.interrupt(music::off, kFast));
    CHECK(f.restore(kFast) == MusicAction::hold);
    CHECK(f.current() == 1);
}

TEST_CASE("sound library: clips by name, tracks of one edition", "[app][audio]") {
    CHECK(music_number_of_track_file("track02.flac") == 1);
    CHECK(music_number_of_track_file("TRACK12.FLAC") == 11);
    CHECK_FALSE(music_number_of_track_file("track01.flac"));
    CHECK_FALSE(music_number_of_track_file("track.flac"));
    CHECK_FALSE(music_number_of_track_file("trackxy.flac"));
    CHECK_FALSE(music_number_of_track_file("track02.wav"));

    const fs::path root = make_data("library");
    const SoundLibrary lib = SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root));
    CHECK(lib.find_clip("turnpage.voc") != nullptr);
    CHECK(lib.find_clip("11203.cd") != nullptr);
    CHECK(lib.find_clip("TIME.CD") == nullptr);
    CHECK(lib.find_clip("NEWS.VOC") == nullptr);
    REQUIRE(lib.tracks.size() == 2);  // edition a only
    CHECK(lib.find_track(1) != nullptr);
    CHECK(lib.find_track(2) != nullptr);
    CHECK(lib.find_track(4) == nullptr);  // track05 belongs to edition b
}

TEST_CASE("sound board: clips, voice, music loop and volumes", "[app][audio]") {
    const fs::path root = make_data("board");
    FakeSink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(kSlow);

    CHECK(board.play_clip("stock.voc"));
    CHECK(board.play_clip(clip::stock));  // twice in one frame: played once
    CHECK(sink.count(Channel::effects, "play") == 1);
    CHECK(sink.calls.back().rate == 11111);
    CHECK_FALSE(board.play_clip(clip::news));  // not in the data
    board.update(16'000);
    CHECK(board.play_clip(clip::stock));
    CHECK(sink.count(Channel::effects, "play") == 2);

    // The message-box voice plays until the sink drained it; Esc stops it.
    const oa4::ui::VoiceHooks voice = board.voice_hooks();
    voice.start("11203.CD");
    CHECK(voice.playing());
    voice.stop();
    CHECK_FALSE(voice.playing());

    // Music: season track decoded in the background, then looped.
    board.game_started(at(4, 1, 0, 1));
    board.wait_for_music();
    REQUIRE(board.playing_track() == 1);
    CHECK(sink.count(Channel::music, "play") == 1);
    const std::size_t queues = sink.count(Channel::music, "queue");
    sink.queued[1] = 0;  // the device played everything
    board.update(16'000);
    CHECK(sink.count(Channel::music, "queue") == queues + 1);

    // Volume 0 stops the music; turning it up starts the current number again (restart from the cached track).
    board.set_volumes(0, 50);
    CHECK(board.playing_track() == 0);
    CHECK(sink.gain[1] == 0.0F);
    CHECK(sink.gain[0] == 0.5F);
    board.set_volumes(100, 100);
    CHECK(board.playing_track() == 1);

    // A spoken number: music off, the digits one after the other, then the music again.
    board.speak_number(205);
    CHECK(board.playing_track() == 0);
    CHECK(board.clip_playing());
    for (int i = 0; i < 5; ++i) {
        sink.queued[0] = 0;
        board.update(16'000);
    }
    CHECK_FALSE(board.clip_playing());
    CHECK(board.director().current() == 1);
    CHECK(board.playing_track() == 1);
}

TEST_CASE("sound board: entering the title resets music and effects like a fresh start (#107, #109, #112)",
          "[app][audio]") {
    const fs::path root = make_data("title");
    fs::copy_file(root / "editions" / "a" / "audio" / "track02.flac",
                  root / "editions" / "a" / "audio" / "track11.flac");
    FakeSink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(kSlow);
    board.game_started(at(4, 1, 0, 1));
    board.wait_for_music();
    REQUIRE(board.playing_track() == 1);
    board.interrupt_music(music::spielinfo);  // Spielinfo open (track 7 is not in the data: silent)
    REQUIRE(board.play_clip(clip::stock));

    board.title_screen();
    CHECK(board.playing_track() == 0);
    CHECK(board.director().current() == 0);
    CHECK_FALSE(board.clip_playing());
    CHECK(sink.queued_samples(Channel::music) == 0);
    board.restore_music();  // the interrupt does not survive the title
    CHECK(board.director().current() == 0);
    CHECK(board.playing_track() == 0);

    // The game-end music keeps playing over the title (the original's behaviour after a won or lost game).
    board.game_started(at(4, 1, 0, 1));
    board.wait_for_music();
    board.game_end();
    board.wait_for_music();
    board.title_screen();
    CHECK(board.director().current() == music::game_end);
    CHECK(board.playing_track() == music::game_end);
    fs::remove_all(root);
}

TEST_CASE("sound board: the season change cuts the track at once; volume 0 keeps it silent (#201)", "[app][audio]") {
    const fs::path root = make_data("season");
    FakeSink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(80);  // SCHNELLGANG: the season change still switches
    GameState s = at(6, 30, 23, 2);
    board.game_started(s);
    board.wait_for_music();
    REQUIRE(board.playing_track() == 1);
    const std::size_t stops = sink.count(Channel::music, "stop");
    next_hour(s);  // 1 July 0:00
    board.on_tick(s);
    CHECK(sink.count(Channel::music, "stop") == stops + 1);  // the spring track stops in the same tick
    board.wait_for_music();
    CHECK(board.playing_track() == 2);
    CHECK(sink.count(Channel::music, "play") == 2);

    // Music volume 0: the change is tracked but nothing plays; turning the volume up plays the new season.
    board.set_volumes(0, 100);
    s = at(9, 30, 23, 2);
    board.on_tick(s);
    next_hour(s);
    board.on_tick(s);
    board.wait_for_music();
    CHECK(board.director().current() == 3);
    CHECK(board.playing_track() == 0);
    CHECK(sink.count(Channel::music, "play") == 2);
    board.set_volumes(100, 100);
    board.wait_for_music();
    CHECK(board.playing_track() == 0);       // track04.flac is not in the data: silent, logged once
    CHECK(board.director().current() == 0);  // a failed start clears the number, as in the original
    board.play_music(1);                     // MUSIK FRUEHLING switches it on again
    board.wait_for_music();
    CHECK(board.playing_track() == 1);

    // MUSIK OHNE: the next season change does not start anything.
    board.play_music(music::off);
    CHECK(board.playing_track() == 0);
    s = at(2, 28, 23, 2);
    board.on_tick(s);
    next_hour(s);
    board.on_tick(s);
    board.wait_for_music();
    CHECK(board.director().current() == 0);
    CHECK(board.playing_track() == 0);
    fs::remove_all(root);
}

TEST_CASE("sound board: without data or device it stays silent", "[app][audio]") {
    FakeSink sink;
    SoundBoard board(SoundLibrary{}, &sink);
    CHECK_FALSE(board.play_clip(clip::turn_page));
    board.game_started(at(4, 1, 0, 1));
    board.wait_for_music();
    CHECK(board.playing_track() == 0);
    CHECK(board.director().current() == 0);  // a failed start clears the number, as in the original
    CHECK(sink.count(Channel::music, "play") == 0);
    CHECK(sink.count(Channel::effects, "play") == 0);

    SoundBoard none(SoundLibrary{}, nullptr);
    none.game_started(at(4, 1, 0, 1));
    none.update(16'000);
    CHECK_FALSE(none.play_clip(clip::stock));
    CHECK_FALSE(none.clip_playing());
    CHECK(none.director().current() == 1);  // tracked, but nothing to play to
}

namespace {

// Sounds of a mod (app::GameArt in the game).
struct FakeModSounds final : ModSounds {
    [[nodiscard]] std::uint64_t sound_generation() const noexcept override { return generation; }
    [[nodiscard]] std::optional<oa4::formats::PcmSound> mod_clip(std::string_view name) override {
        const auto it = clips.find(std::string(name));
        return it == clips.end() ? std::nullopt : std::optional{it->second};
    }
    [[nodiscard]] std::optional<oa4::content::MusicFile> mod_music(int number) override {
        return number == music_number ? music : std::nullopt;
    }
    std::uint64_t generation = 1;
    int music_number = 1;  // the music number the mod replaces
    std::map<std::string, oa4::formats::PcmSound> clips;
    std::optional<oa4::content::MusicFile> music;
};

oa4::formats::PcmSound square(std::uint32_t rate, std::size_t frames, std::int16_t level) {
    oa4::formats::PcmSound s;
    s.sample_rate = rate;
    s.channels = 1;
    for (std::size_t i = 0; i < frames; ++i) {
        s.samples.push_back(static_cast<std::int16_t>((i / 8) % 2 == 0 ? level : -level));
    }
    return s;
}

}  // namespace

TEST_CASE("sound board: mod clips and music, normalised, back to the originals", "[app][audio][mods]") {
    const fs::path root = make_data("mods");
    FakeSink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    FakeModSounds mods;
    mods.clips["TURNPAGE.VOC"] = square(8000, 400, 20000);
    oa4::content::MusicFile music;
    music.bytes = oa4::formats::encode_wav(square(22050, 11025, 1000));  // 0.5 s, quiet
    music.kind = oa4::content::SoundFileKind::wav;
    music.source.layer = "'m' (test)";
    music.source.path = "music/TRACK02.wav";
    mods.music = music;
    board.set_mod_sounds(&mods);
    const auto last_play = [&sink](Channel c) {
        for (auto it = sink.calls.rbegin(); it != sink.calls.rend(); ++it) {
            if (it->channel == c && it->what == "play") {
                return *it;
            }
        }
        return FakeSink::Call{c, "none", 0, 0, 0};
    };

    // The clip is the mod's, as loud as the original it replaces (0x90 = +16 of 128: RMS 0.125).
    REQUIRE(board.play_clip(clip::turn_page));
    CHECK(last_play(Channel::effects).rate == 8000);
    CHECK(last_play(Channel::effects).samples == 400);
    oa4::formats::PcmSound played{.sample_rate = 8000, .channels = 1, .samples = sink.last[0]};
    CHECK(std::abs(oa4::content::measure_loudness(played).rms - 0.125) < 0.005);
    board.update(0);

    // The music: the mod's track in CD format (0.5 s = 22050 stereo frames), raised towards the target loudness.
    board.game_started(at(4, 1, 0, 1));
    board.wait_for_music();
    REQUIRE(board.playing_track() == 1);
    CHECK(last_play(Channel::music).rate == oa4::content::kCdSampleRate);
    CHECK(last_play(Channel::music).samples == 22050U * 2);
    played = {.sample_rate = 44100, .channels = 2, .samples = sink.last[1]};
    CHECK(oa4::content::measure_loudness(played).rms > 0.1);

    // A broken mod track: the CD track plays (0.1 s = 4410 stereo frames).
    mods.music->bytes = {1, 2, 3};
    ++mods.generation;
    board.update(0);  // new generation: caches dropped, the playing music restarts
    board.wait_for_music();
    REQUIRE(board.playing_track() == 1);
    CHECK(last_play(Channel::music).samples == 4410U * 2);

    // A mod replacing the summer music (music/TRACK03): the season change plays it, not the CD track.
    mods.music_number = 2;
    mods.music->bytes = oa4::formats::encode_wav(square(22050, 11025, 1000));
    ++mods.generation;
    board.update(0);
    board.wait_for_music();
    REQUIRE(board.playing_track() == 1);
    CHECK(last_play(Channel::music).samples == 4410U * 2);  // spring: the CD track
    GameState s = at(6, 30, 23, 2);
    board.on_tick(s);
    next_hour(s);
    board.on_tick(s);
    board.wait_for_music();
    REQUIRE(board.playing_track() == 2);
    CHECK(last_play(Channel::music).samples == 22050U * 2);  // summer: the mod's file

    // No mods any more: the original clip (100 samples at 11111 Hz).
    mods.clips.clear();
    mods.music.reset();
    ++mods.generation;
    board.update(0);
    REQUIRE(board.play_clip(clip::turn_page));
    CHECK(last_play(Channel::effects).samples == 100);
    board.wait_for_music();
}
