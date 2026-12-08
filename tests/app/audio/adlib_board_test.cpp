// AdLib music of the English floppy edition through the sound board (issue #279): the song lookup, live synthesis on
// the music channel, once/looping, the "speed > 61" rule and the CD track taking precedence. Synthetic song only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "../../formats/adlib_synthetic.hpp"
#include "../../test_tmp.hpp"
#include "data_set.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/sound_file.hpp"
#include "oa4/formats/opl2.hpp"
#include "oa4/formats/wav.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4::app::audio;

struct Sink final : AudioSink {
    void play(Channel c, std::span<const std::int16_t> s, std::uint32_t rate, std::uint16_t ch) override {
        ++plays;
        queued[static_cast<std::size_t>(c)] = s.size();
        last_rate = rate;
        last_channels = ch;
    }
    void queue(Channel c, std::span<const std::int16_t> s) override {
        ++queues;
        queued[static_cast<std::size_t>(c)] += s.size();
    }
    void stop(Channel c) override {
        ++stops;
        queued[static_cast<std::size_t>(c)] = 0;
    }
    [[nodiscard]] std::size_t queued_samples(Channel c) const override { return queued[static_cast<std::size_t>(c)]; }
    void set_volume(Channel, float) override {}

    int plays = 0;
    int queues = 0;
    int stops = 0;
    std::uint32_t last_rate = 0;
    std::uint16_t last_channels = 0;
    std::array<std::size_t, 2> queued{};
};

void write(const fs::path& file, const std::vector<std::uint8_t>& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
}

fs::path make_floppy(const char* name, bool broken = false, bool with_cd_track = false) {
    const fs::path root = oa4::test::unique_root("oa4-adlib-test") / name;
    fs::remove_all(root);
    const fs::path files = root / "editions" / "floppy" / "files";
    const std::vector<std::uint8_t> song =
        broken ? std::vector<std::uint8_t>(100, 7)
               : std::vector<std::uint8_t>(oa4::test::kSyntheticAdlm.begin(), oa4::test::kSyntheticAdlm.end());
    write(files / "NW1.ADD", song);
    write(files / "NW7.ADD", song);
    write(files / "NW99.ADD", song);  // not a music number
    write(files / "ADLIBM.COM", {1, 2, 3});
    if (with_cd_track) {
        std::vector<std::uint8_t> pcm(std::size_t{4410} * 4);
        for (std::size_t i = 0; i < pcm.size(); ++i) {
            pcm[i] = static_cast<std::uint8_t>(i * 7);
        }
        write(root / "editions" / "floppy" / "audio" / "track02.flac", oa4::content::encode_flac(pcm, 0));
    }
    return root;
}

oa4::sim::GameState april() {
    oa4::sim::GameState s;
    s.year = 3;
    s.month = 4;
    s.day = 1;
    s.hour = 0;
    s.weekday = 1;
    s.season = 0;
    return s;
}

}  // namespace

TEST_CASE("adlib: music numbers of the file names", "[app][audio][adlib]") {
    CHECK(music_number_of_adlib_file("NW1.ADD") == 1);
    CHECK(music_number_of_adlib_file("nw11.add") == 11);
    CHECK_FALSE(music_number_of_adlib_file("NW0.ADD"));
    CHECK_FALSE(music_number_of_adlib_file("NW13.ADD"));
    CHECK_FALSE(music_number_of_adlib_file("NW99.ADD"));
    CHECK_FALSE(music_number_of_adlib_file("NW.ADD"));
    CHECK_FALSE(music_number_of_adlib_file("NWx.ADD"));
    CHECK_FALSE(music_number_of_adlib_file("NW1.COM"));
}

TEST_CASE("adlib: the sound board plays the floppy's AdLib song and loops it", "[app][audio][adlib]") {
    const fs::path root = make_floppy("play");
    const SoundLibrary lib = SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root));
    CHECK(lib.adlib.size() == 2);
    CHECK(lib.find_adlib(1) != nullptr);
    CHECK(lib.find_adlib(7) != nullptr);
    CHECK(lib.find_adlib(2) == nullptr);
    CHECK(lib.tracks.empty());

    Sink sink;
    SoundBoard board(lib, &sink);
    board.set_speed(40);
    board.game_started(april());
    CHECK(board.playing_track() == 1);
    CHECK(sink.plays == 1);
    CHECK(sink.last_rate == oa4::formats::Opl2::kSampleRate);
    CHECK(sink.last_channels == 2);
    board.update(16'000);
    CHECK(sink.queues > 0);  // topped up to the low-water mark

    // the music keeps coming for far longer than the 35-tick song: it loops
    for (int i = 0; i < 400; ++i) {
        sink.queued[1] = 0;  // the device played everything
        board.update(16'000);
    }
    CHECK(board.playing_track() == 1);
    const int queues = sink.queues;
    sink.queued[1] = 0;
    board.update(16'000);
    CHECK(sink.queues > queues);
}

TEST_CASE("adlib: music 7 plays once and the queue stops", "[app][audio][adlib]") {
    const fs::path root = make_floppy("once");
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(40);
    board.game_started(april());
    board.interrupt_music(7);  // Spielinfo
    CHECK(board.playing_track() == 7);
    for (int i = 0; i < 400; ++i) {
        sink.queued[1] = 0;
        board.update(16'000);
    }
    const int queues = sink.queues;
    for (int i = 0; i < 20; ++i) {
        sink.queued[1] = 0;
        board.update(16'000);
    }
    CHECK(sink.queues == queues);  // finished: nothing more is queued
    // restoring the season music starts the looping song again
    board.restore_music();
    CHECK(board.playing_track() == 1);
}

TEST_CASE("adlib: at speed > 61 a dropped request leaves the playing song alone", "[app][audio][adlib]") {
    const fs::path root = make_floppy("fast");
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(40);
    board.game_started(april());
    REQUIRE(board.playing_track() == 1);
    board.update(16'000);
    const int stops = sink.stops;
    board.set_speed(70);
    board.play_music(8);  // music 8 is dropped at this speed
    CHECK(board.playing_track() == 1);
    CHECK(sink.stops == stops);
}

TEST_CASE("adlib: a damaged song stays silent without an exception", "[app][audio][adlib]") {
    const fs::path root = make_floppy("broken", true);
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(40);
    CHECK_NOTHROW(board.game_started(april()));
    CHECK(board.playing_track() == 0);
    CHECK(sink.plays == 0);
    CHECK_NOTHROW(board.update(16'000));
}

TEST_CASE("adlib: a CD track of the data folder wins over the AdLib song", "[app][audio][adlib]") {
    const fs::path root = make_floppy("cd", false, true);
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(40);
    board.game_started(april());
    board.wait_for_music();
    CHECK(board.playing_track() == 1);
    CHECK(sink.last_rate == 44100);
}

namespace {

// Both sources: the CD tracks (music 1 = track02) of one edition and the AdLib songs of the floppy edition.
fs::path make_both(const char* name) {
    const fs::path root = make_floppy(name);
    std::vector<std::uint8_t> pcm(std::size_t{4410} * 4);
    for (std::size_t i = 0; i < pcm.size(); ++i) {
        pcm[i] = static_cast<std::uint8_t>(i * 7);
    }
    write(root / "editions" / "cd" / "audio" / "track02.flac", oa4::content::encode_flac(pcm, 0));
    return root;
}

struct FakeMods final : ModSounds {
    [[nodiscard]] std::uint64_t sound_generation() const noexcept override { return 1; }
    [[nodiscard]] std::optional<oa4::formats::PcmSound> mod_clip(std::string_view) override { return std::nullopt; }
    [[nodiscard]] std::optional<oa4::content::MusicFile> mod_music(int number) override {
        if (number != 1) {
            return std::nullopt;
        }
        oa4::formats::PcmSound s{
            .sample_rate = 22050, .channels = 1, .samples = std::vector<std::int16_t>(11025, 1000)};
        oa4::content::MusicFile f;
        f.bytes = oa4::formats::encode_wav(s);
        f.kind = oa4::content::SoundFileKind::wav;
        f.source.layer = "'m' (test)";
        f.source.path = "music/TRACK02.wav";
        return f;
    }
};

}  // namespace

TEST_CASE("music source (#289): what is offered, and the choice picks the source", "[app][audio][adlib][options]") {
    const fs::path root = make_both("source");
    const SoundLibrary lib = SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root));
    Sink sink;
    SoundBoard board(lib, &sink);
    board.set_speed(40);
    CHECK(board.source_available(MusicSource::automatic));
    CHECK(board.source_available(MusicSource::cd));
    CHECK(board.source_available(MusicSource::adlib));
    CHECK_FALSE(board.source_available(MusicSource::mod));  // no mod
    FakeMods mods;
    board.set_mod_sounds(&mods);
    CHECK(board.source_available(MusicSource::mod));

    // Automatic (#379): the mod, then the one session source = CD; music 7 has no CD track and stays silent, it does
    // not fall back to the AdLib song.
    CHECK(board.effective_source(1) == MusicSource::mod);
    board.set_mod_sounds(nullptr);
    CHECK(board.effective_source(1) == MusicSource::cd);
    CHECK(board.effective_source(7) == MusicSource::cd);

    // AdLib forced: music 1 plays the song (the sink gets the OPL rate), the CD track stays unused.
    board.set_music_source(MusicSource::adlib, false);
    board.game_started(april());
    board.wait_for_music();
    CHECK(board.playing_track() == 1);
    CHECK(sink.last_rate == oa4::formats::Opl2::kSampleRate);
    // Back to CD while playing: the music restarts from the CD track.
    board.set_music_source(MusicSource::cd, false);
    board.wait_for_music();
    CHECK(board.playing_track() == 1);
    CHECK(sink.last_rate == 44100);
    CHECK(board.effective_source(7) == MusicSource::cd);  // no CD track 7: automatic, which stays on CD

    // Mod forced with a mod that has no track for the number: the order of automatic.
    board.set_mod_sounds(&mods);
    board.set_music_source(MusicSource::mod, false);
    CHECK(board.effective_source(1) == MusicSource::mod);
    CHECK(board.effective_source(7) == MusicSource::cd);
}

TEST_CASE("music source (#289): Classic plays the edition's own music, never a mod's", "[app][audio][adlib][options]") {
    const fs::path root = make_both("classic");
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    FakeMods mods;
    board.set_mod_sounds(&mods);
    board.set_music_source(MusicSource::automatic, true);
    CHECK(board.effective_source(1) == MusicSource::cd);
    CHECK(board.effective_source(7) == MusicSource::cd);
    CHECK_FALSE(board.source_available(MusicSource::mod));
    board.set_music_source(MusicSource::mod, true);  // a stored mod choice is no mod in Classic
    CHECK(board.effective_source(1) == MusicSource::cd);
    board.set_music_source(MusicSource::adlib, true);
    CHECK(board.effective_source(1) == MusicSource::adlib);
}

TEST_CASE("music source (#289): without any music only automatic is offered", "[app][audio][options]") {
    SoundBoard board(SoundLibrary{}, nullptr);
    CHECK(board.source_available(MusicSource::automatic));
    CHECK_FALSE(board.source_available(MusicSource::cd));
    CHECK_FALSE(board.source_available(MusicSource::adlib));
    CHECK_FALSE(board.source_available(MusicSource::mod));
    CHECK(parse_music_source("adlib") == MusicSource::adlib);
    CHECK_FALSE(parse_music_source("tape"));
}

TEST_CASE("music source (#379): automatic on a CD edition never plays AdLib", "[app][audio][adlib][options]") {
    const fs::path root = make_both("cdonly");
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(40);
    board.game_started(april());
    board.wait_for_music();
    CHECK(board.playing_track() == 1);
    CHECK(sink.last_rate == 44100);
    const int plays = sink.plays;
    board.play_music(7);  // no CD track 7, but an AdLib song exists
    board.wait_for_music();
    CHECK(board.playing_track() == 0);
    CHECK(sink.plays == plays);  // silent, nothing started on the sink
}

TEST_CASE("music source (#379): a floppy edition uses AdLib", "[app][audio][adlib][options]") {
    const fs::path root = make_floppy("floppyonly");
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    CHECK(board.effective_source(1) == MusicSource::adlib);
    CHECK(board.effective_source(2) == MusicSource::adlib);  // no song 2: silent, still not another source
}

TEST_CASE("music source (#379): a one-shot song is followed by the season track", "[app][audio][adlib]") {
    const fs::path root = make_floppy("oneshot");
    Sink sink;
    SoundBoard board(SoundLibrary::from_data_set(oa4::viewer::DataSet::scan(root)), &sink);
    board.set_speed(40);
    board.game_started(april());
    board.play_music(7);  // plays once
    CHECK(board.playing_track() == 7);
    for (int i = 0; i < 400 && board.playing_track() == 7; ++i) {
        sink.queued[1] = 0;
        board.update(16'000);
    }
    CHECK(board.playing_track() == 1);
    CHECK(board.director().current() == 1);
}
