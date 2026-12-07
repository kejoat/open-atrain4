// Mod sounds, music and fonts (issue #26): decoding WAV / Ogg Vorbis / FLAC, the sound checks, loudness and CD format,
// the per-layer file preference and fonts with metrics and the fallback to the game font's glyphs. Synthetic data and
// the sample mod examples/mods/sound_and_type (own work, CC0).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "memory_layer.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/content/sound_file.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/formats/wav.hpp"
#include "oa4/mods/asset_check.hpp"
#include "oa4_test_paths.hpp"

namespace {

using namespace oa4;
using Bytes = std::vector<std::uint8_t>;
using test::bytes_of;
using test::MemoryLayer;

Bytes read_file(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Bytes example_ogg() {
    return read_file(std::filesystem::path(OA4_EXAMPLE_MODS_DIR) / "sound_and_type/music/TRACK02.ogg");
}

formats::PcmSound sine(std::uint32_t rate, std::uint16_t channels, double amplitude, std::size_t frames) {
    formats::PcmSound s;
    s.sample_rate = rate;
    s.channels = channels;
    for (std::size_t i = 0; i < frames; ++i) {
        const auto v =
            static_cast<std::int16_t>(std::lround(amplitude * 32767.0 * std::sin(static_cast<double>(i) * 0.05)));
        for (std::uint16_t c = 0; c < channels; ++c) {
            s.samples.push_back(v);
        }
    }
    return s;
}

std::shared_ptr<MemoryLayer> layer(std::string id, std::map<std::string, Bytes> files) {
    return std::make_shared<MemoryLayer>(std::move(id), std::move(files));
}

}  // namespace

TEST_CASE("Sound files: WAV, Ogg Vorbis and FLAC decode; broken files are refused", "[content][mods][sound]") {
    const formats::PcmSound ogg = content::decode_sound_file(example_ogg(), content::SoundFileKind::ogg, "TRACK02.ogg");
    CHECK(ogg.sample_rate == 22050);
    CHECK(ogg.channels == 1);
    // The 8-second loop (the encoder's priming may cost a few samples at the edges).
    CHECK(static_cast<double>(ogg.samples.size()) > 7.9 * ogg.sample_rate);
    CHECK(static_cast<double>(ogg.samples.size()) < 8.1 * ogg.sample_rate);
    CHECK_FALSE(content::check_sound(ogg));
    CHECK(content::measure_loudness(ogg).peak > 0.1);

    const formats::PcmSound wav = sine(8000, 2, 0.5, 4000);
    const formats::PcmSound back =
        content::decode_sound_file(formats::encode_wav(wav), content::SoundFileKind::wav, "a.wav");
    CHECK(back.samples == wav.samples);

    CHECK_THROWS(content::decode_sound_file(bytes_of("OggS not really"), content::SoundFileKind::ogg, "x.ogg"));
    Bytes cut = example_ogg();
    cut.resize(cut.size() / 3);
    try {  // a cut stream either ends early or is refused; it must never crash or hang
        const formats::PcmSound part = content::decode_sound_file(cut, content::SoundFileKind::ogg, "cut.ogg");
        CHECK(part.samples.size() < ogg.samples.size());
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).starts_with("cut.ogg"));
    }
    // FLAC must be CD format (the importer's codec); a WAV is no FLAC.
    CHECK_THROWS(content::decode_sound_file(formats::encode_wav(wav), content::SoundFileKind::flac, "x.flac"));
    const Bytes pcm(std::size_t{content::kCdSampleRate} * 4, 0);
    const formats::PcmSound flac =
        content::decode_sound_file(content::encode_flac(pcm, 0), content::SoundFileKind::flac, "x.flac");
    CHECK(flac.channels == 2);
    CHECK(flac.samples.size() == content::kCdSampleRate * 2);

    CHECK(content::sound_file_kind("music/track02.OGG") == content::SoundFileKind::ogg);
    CHECK_FALSE(content::sound_file_kind("sounds/BEEP.VOC.mp3"));
    formats::PcmSound fast = wav;
    fast.sample_rate = 96000;
    CHECK(*content::check_sound(fast) == "96000 Hz, allowed 4000..48000");
    CHECK(*content::check_sound(formats::PcmSound{.sample_rate = 8000, .channels = 1, .samples = {}}) == "no samples");
}

TEST_CASE("Sound files: loudness normalisation and the CD format", "[content][mods][sound]") {
    formats::PcmSound quiet = sine(22050, 1, 0.05, 22050);
    const double gain = content::normalise_loudness(quiet, content::kDefaultTargetRms);
    CHECK(gain == Catch::Approx(content::kMaxNormaliseGain));  // +12 dB at most: 0.035 RMS -> 0.14, not 0.158
    CHECK(content::measure_loudness(quiet).rms == Catch::Approx(0.05 / std::sqrt(2.0) * 4).epsilon(0.02));

    formats::PcmSound loud = sine(22050, 1, 0.99, 22050);
    content::normalise_loudness(loud, 0.9);  // would clip: held at -1 dBFS peak
    CHECK(content::measure_loudness(loud).peak <= content::kNormalisePeak + 0.001);

    formats::PcmSound mid = sine(22050, 1, 0.5, 22050);
    content::normalise_loudness(mid, 0.2);
    CHECK(content::measure_loudness(mid).rms == Catch::Approx(0.2).epsilon(0.01));

    formats::PcmSound silence = sine(22050, 1, 0.0, 100);
    CHECK(content::normalise_loudness(silence, 0.2) == 1.0);

    const formats::PcmSound mono = sine(22050, 1, 0.5, 1000);
    const formats::PcmSound cd = content::to_cd_format(mono);
    CHECK(cd.sample_rate == content::kCdSampleRate);
    CHECK(cd.channels == 2);
    CHECK(cd.samples.size() == 2000 * 2);
    CHECK(cd.samples[400] == cd.samples[401]);    // mono on both channels
    CHECK(cd.samples[400] == mono.samples[100]);  // every second output frame is an input frame
    const formats::PcmSound same = content::to_cd_format(sine(44100, 2, 0.5, 10));
    CHECK(same.samples == sine(44100, 2, 0.5, 10).samples);
}

TEST_CASE("Replacements: sounds per layer WAV, Ogg, FLAC; music by CD track", "[content][mods][sound]") {
    const Bytes wav = formats::encode_wav(sine(8000, 1, 0.3, 800));
    const Bytes ogg = example_ogg();
    content::Vfs vfs;
    vfs.mount(layer("low", {{"sounds/BEEP.VOC.wav", wav}, {"sounds/NEWS.VOC.wav", wav}}));
    vfs.mount(layer("high", {{"sounds/BEEP.VOC.ogg", ogg},
                             {"sounds/NEWS.VOC.wav", bytes_of("RIFF broken")},
                             {"sounds/NEWS.VOC.flac", bytes_of("fLaC broken")},
                             {"sounds/TURNPAGE.VOC.ogg", ogg},
                             {"sounds/TURNPAGE.VOC.wav", wav},
                             {"music/track02.ogg", ogg}}));
    content::Replacements r(vfs);

    const auto beep = r.sound("BEEP.VOC");  // the higher mod's Ogg beats the lower mod's WAV
    REQUIRE(beep);
    CHECK(beep->source.mod == "high");
    CHECK(beep->sound.sample_rate == 22050);
    const auto turn = r.sound("turnpage.voc");  // within a mod: WAV first
    REQUIRE(turn);
    CHECK(turn->source.path == "sounds/TURNPAGE.VOC.wav");
    const auto news = r.sound("NEWS.VOC");  // both of the higher mod broken: the lower mod's
    REQUIRE(news);
    CHECK(news->source.mod == "low");
    CHECK(r.rejections().size() == 2);

    CHECK(content::music_replacement_paths(1).at(1) == "music/TRACK02.ogg");
    const auto music = r.music(1);
    REQUIRE(music);
    CHECK(music->kind == content::SoundFileKind::ogg);
    CHECK(music->bytes == ogg);
    CHECK_FALSE(r.music(2));
}

TEST_CASE("Replacements: fonts with metrics keep the game font's other glyphs", "[content][mods][font]") {
    // A 16-pixel original whose glyph g has every row = g (so each glyph is recognisable).
    Bytes rows;
    for (std::size_t g = 0; g < 128; ++g) {
        rows.insert(rows.end(), 16, static_cast<std::uint8_t>(g));
    }
    const formats::BitmapFont original("ASC16L.M16", formats::FontVariant::large, 16, rows);
    formats::IndexedImage sheet{.width = 128, .height = 16, .pixels = Bytes(128 * 16, 0)};
    sheet.pixels[0] = 1;      // cell 0, row 0, x 0
    sheet.pixels[8 + 7] = 1;  // cell 1, row 0, x 7
    const Bytes png = formats::encode_png_gray1(sheet);

    content::Vfs vfs;
    vfs.mount(layer("plain", {{"fonts/ASC16S.M16.png", png}}));
    vfs.mount(layer("digits", {{"fonts/ASC16L.M16.png", png},
                               {"fonts/ASC16L.M16.json", bytes_of(R"({"cell_height": 16, "glyphs": "AÖ"})")}}));
    vfs.mount(layer("bad", {{"fonts/ASC08L.M08.png",
                             formats::encode_png_gray1({.width = 128, .height = 8, .pixels = Bytes(128 * 8, 0)})},
                            {"fonts/ASC08L.M08.json", bytes_of(R"({"glyphs": "Ä"})")}}));
    content::Replacements r(vfs);

    // Metrics: cell 0 is 'A', cell 1 is 'Ö' (code 'g'); everything else is the original's.
    const auto f = r.font("ASC16L.M16", original, mods::parse_font_metrics);
    REQUIRE(f);
    CHECK(f->glyph_count() == 128);
    CHECK(f->glyph('A' - 0x20)[0] == 0x80);
    CHECK(f->glyph('A' - 0x20)[1] == 0x00);
    CHECK(f->glyph('g' - 0x20)[0] == 0x01);
    CHECK(f->glyph('0' - 0x20)[5] == '0' - 0x20);  // fallback to the game font
    CHECK(f->glyph(0)[0] == 0);                    // the space is the original's too (not listed)

    // No metrics: cells with pixels replace (glyph 0 = the space always, glyph 1 = '!'); empty cells fall back.
    const formats::BitmapFont small("ASC16S.M16", formats::FontVariant::small, 16, rows);
    const auto s = r.font("ASC16S.M16", small, mods::parse_font_metrics);
    REQUIRE(s);
    CHECK(s->glyph(0)[0] == 0x80);
    CHECK(s->glyph(1)[0] == 0x01);
    CHECK(s->glyph(2)[3] == 2);

    // Metrics with a character the 8-pixel font does not have: rejected, the original stays.
    const formats::BitmapFont tiny("ASC08L.M08", formats::FontVariant::large, 8, Bytes(68 * 8, 0));
    CHECK_FALSE(r.font("ASC08L.M08", tiny, mods::parse_font_metrics));
    CHECK(r.rejections().back().reason.find("is not in the game's ASC08L.M08") != std::string::npos);
    // A metrics file but no reader for it: rejected.
    CHECK_FALSE(r.font("ASC16L.M16", original));
    CHECK(r.rejections().back().reason.ends_with("cannot be read here"));

    // What mod check reports.
    const content::GameFont& large = *content::find_game_font("asc16l.m16");
    const content::FontMetrics digits{.cell_height = 16, .glyphs = std::string("0123456789")};
    const content::FontSheet ds = content::read_font_sheet(png, &digits, large, "sheet");
    CHECK(ds.glyphs.size() == 10);
    CHECK(content::missing_umlauts(ds, large) == std::vector<std::string>{"Ä", "Ö", "Ü", "ß"});
    CHECK(content::missing_characters(ds, large).front() == " ");
    CHECK(content::missing_umlauts(ds, *content::find_game_font("ASC08S.M08")).empty());  // no umlauts there
    const content::FontMetrics wrong{.cell_height = 8, .glyphs = std::nullopt};
    CHECK_THROWS(content::read_font_sheet(png, &wrong, large, "sheet"));
    CHECK_THROWS(
        content::read_font_sheet(formats::encode_png_gray1({.width = 128, .height = 17, .pixels = Bytes(128 * 17, 0)}),
                                 nullptr, large, "sheet"));
}

TEST_CASE("Font metrics: only cell_height and glyphs, game characters only", "[mods][font]") {
    const auto parse = [](std::string_view json) { return mods::parse_font_metrics(bytes_of(json), "m.json"); };
    CHECK(parse(R"({"glyphs": "ÄB"})").glyphs == std::string("fB"));
    CHECK(parse(R"({"cell_height": 8})").cell_height == 8);
    CHECK_THROWS(parse(R"({"cell_height": 12})"));
    CHECK_THROWS(parse(R"({"glyphs": "abc"})"));  // the fonts have no lower case
    CHECK_THROWS(parse(R"({"glyphs": ""})"));
    CHECK_THROWS(parse(R"({"advance": 6})"));
    CHECK_THROWS(parse("[1]"));
}
