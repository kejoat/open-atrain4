// The launcher's video lists and the VideoPlayer (docs/spec/formats/mux-video.md "Where the original plays them") on
// synthetic MUX files written from the spec; no game data.
#include "oa4/app/video_player.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../formats/mux_writer.hpp"
#include "../test_tmp.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::test::mux;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-video-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_file(const fs::path& path, const Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void write_text(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
}

// A video whose frame k is filled with colour first + k; palette entry i = (i, i, i) * 4; 4 audio samples.
Bytes solid_video(std::uint16_t w, std::uint16_t h, int frames, std::uint8_t first) {
    std::vector<Bytes> blocks;
    for (int k = 0; k < frames; ++k) {
        Bytes b;
        if (k == 0) {
            chunk(b, formats::mux_chunk::audio_first, Bytes{0x80, 0x90, 0x70, 0x80});
            Bytes pal(768);
            for (std::size_t i = 0; i < 768; ++i) {
                pal[i] = static_cast<std::uint8_t>((i / 3) * 4 % 256);
            }
            chunk(b, formats::mux_chunk::palette, pal);
        }
        const Bytes pic(std::size_t{w} * h, static_cast<std::uint8_t>(first + k));
        chunk(b, formats::mux_chunk::frame, frame_record(0, encode(pic, nullptr), k % 2 == 1));
        chunk(b, formats::mux_chunk::frame_number, frame_number(static_cast<std::uint16_t>(k)));
        blocks.push_back(b);
    }
    blocks.push_back(end_block());
    return mux_file(w, h, blocks);
}

app::FindMediaFile finder(const fs::path& dir) {
    return [dir](std::string_view name) -> std::optional<fs::path> {
        std::string upper(name);
        for (char& c : upper) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        const fs::path p = dir / upper;
        return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
    };
}

constexpr std::int64_t kFrameUs = 83'323;  // timer 8285

}  // namespace

TEST_CASE("video lists: one name per line, trimmed and upper case", "[app][video]") {
    CHECK(app::parse_video_list("credi_al.mux\r\n logo_EU.mux \r\n\r\n") ==
          std::vector<std::string>{"CREDI_AL.MUX", "LOGO_EU.MUX"});
    CHECK(app::parse_video_list("sbwg.mux\r\n\r\n") == std::vector<std::string>{"SBWG.MUX"});
    CHECK(app::parse_video_list("vblg.mux") == std::vector<std::string>{"VBLG.MUX"});
    CHECK(app::parse_video_list("\r\n").empty());
}

TEST_CASE("video lists of the launcher: intro, lose and win; dub or English", "[app][video]") {
    const auto intro = app::video_list_names(app::VideoEvent::intro, true);
    REQUIRE(intro.size() == 2);
    CHECK(intro[0].file == "MUXS1.CFG");
    CHECK(intro[1].file == "MUXS2HP.CFG");
    CHECK(intro[1].fallback == "MUXS2H.CFG");
    const auto lost = app::video_list_names(app::VideoEvent::game_lost, false);
    REQUIRE(lost.size() == 1);
    CHECK(lost[0].file == "MUXSLOSH.CFG");
    CHECK(lost[0].fallback.empty());
    const auto won = app::video_list_names(app::VideoEvent::game_won, true);
    REQUIRE(won.size() == 1);
    CHECK(won[0].file == "MUXSWHP.CFG");
    CHECK(won[0].fallback == "MUXSWINH.CFG");
}

TEST_CASE("resolve_videos: English list when the dub is missing, missing videos skipped", "[app][video]") {
    const fs::path dir = temp_dir("resolve");
    write_text(dir / "MUXS1.CFG", "a.mux\r\nmissing.mux\r\n");
    write_text(dir / "MUXS2H.CFG", "b.mux\r\n");
    write_file(dir / "A.MUX", solid_video(8, 2, 1, 1));
    write_file(dir / "B.MUX", solid_video(8, 2, 1, 1));
    const auto lists = app::resolve_videos(app::VideoEvent::intro, true, finder(dir));
    REQUIRE(lists.size() == 2);
    CHECK(lists[0] == std::vector<fs::path>{dir / "A.MUX"});
    CHECK(lists[1] == std::vector<fs::path>{dir / "B.MUX"});
    CHECK(app::resolve_videos(app::VideoEvent::game_won, false, finder(dir)).empty());
    CHECK(app::resolve_videos(app::VideoEvent::intro, false, {}).empty());
}

TEST_CASE("VideoPlayer: frames at 12 per second, 320x200 stretched to 640x480, then the next video", "[app][video]") {
    const fs::path dir = temp_dir("play");
    write_file(dir / "LOW.MUX", solid_video(320, 200, 3, 10));
    write_file(dir / "HIGH.MUX", solid_video(640, 480, 2, 50));
    app::VideoPlayer player({{dir / "LOW.MUX", dir / "HIGH.MUX"}});
    CHECK_FALSE(player.finished());
    render::Framebuffer8 canvas({640, 480}, 7);

    REQUIRE(player.update(0, nullptr));
    CHECK(player.current_frame() == 0);
    player.draw(canvas);
    CHECK(canvas.at({0, 0}) == 10);
    CHECK(canvas.at({639, 479}) == 10);
    CHECK(player.palette().colors[1] ==
          formats::Rgb{formats::expand_6bit(1), formats::expand_6bit(1), formats::expand_6bit(1)});

    REQUIRE(player.update(kFrameUs - 1, nullptr));
    CHECK(player.current_frame() == 0);
    REQUIRE(player.update(1, nullptr));
    CHECK(player.current_frame() == 1);
    REQUIRE(player.update(kFrameUs, nullptr));
    CHECK(player.current_frame() == 2);
    player.draw(canvas);
    CHECK(canvas.at({320, 240}) == 12);

    // Three frames are over: the second video starts with its first frame.
    REQUIRE(player.update(kFrameUs, nullptr));
    CHECK(player.current_name().ends_with("HIGH.MUX"));
    CHECK(player.current_frame() == 0);
    player.draw(canvas);
    CHECK(canvas.at({639, 479}) == 50);
    REQUIRE(player.update(kFrameUs, nullptr));
    CHECK(player.current_frame() == 1);
    CHECK_FALSE(player.update(kFrameUs, nullptr));
    CHECK(player.finished());
}

TEST_CASE("VideoPlayer: real time at any render frame rate (12 frames per second)", "[app][video]") {
    const fs::path dir = temp_dir("rate");
    write_file(dir / "A.MUX", solid_video(8, 2, 40, 1));
    // Steps of an unlocked loop (1 ms), 240 Hz, 144 Hz, 60 Hz; frame k is due at k * 1/12 s, never earlier.
    for (const std::int64_t step : {1'000LL, 4'167LL, 6'944LL, 16'667LL}) {
        INFO("step " << step << " us");
        app::VideoPlayer player({{dir / "A.MUX"}});
        REQUIRE(player.update(0, nullptr));
        std::int64_t now = 0;
        while (now + step < 3'000'000) {
            REQUIRE(player.update(step, nullptr));
            now += step;
            CHECK(player.current_frame() == now / kFrameUs);
        }
        CHECK(player.current_frame() >= 35);  // about 3 s: frames 0..35 or 36
    }
}

TEST_CASE("VideoPlayer: S skips a video, Esc the rest of its list; broken files are skipped", "[app][video]") {
    const fs::path dir = temp_dir("skip");
    write_file(dir / "A.MUX", solid_video(8, 2, 5, 1));
    write_file(dir / "B.MUX", solid_video(8, 2, 5, 20));
    write_file(dir / "C.MUX", solid_video(8, 2, 5, 40));
    write_file(dir / "BAD.MUX", Bytes(100, 0x55));
    app::VideoPlayer player({{dir / "A.MUX", dir / "B.MUX", dir / "C.MUX"}, {dir / "BAD.MUX", dir / "C.MUX"}});
    REQUIRE(player.update(0, nullptr));
    CHECK(player.current_name().ends_with("A.MUX"));
    player.skip_video(nullptr);
    REQUIRE(player.update(0, nullptr));
    CHECK(player.current_name().ends_with("B.MUX"));
    player.skip_list(nullptr);  // C of the first list is dropped, the second list plays (BAD is skipped)
    REQUIRE(player.update(0, nullptr));
    CHECK(player.current_name().ends_with("C.MUX"));
    player.skip_list(nullptr);
    CHECK_FALSE(player.update(0, nullptr));
    CHECK(player.finished());
}

TEST_CASE("start list ends with the full-screen ENTERING clip, as MUXS2H.CFG does", "[app][video]") {
    const fs::path dir = temp_dir("entering");
    write_text(dir / "MUXS1.CFG", "logo.mux\r\n");
    write_text(dir / "MUXS2H.CFG", "host2.mux\r\nsbae.mux\r\nentering.mux\r\n");
    write_file(dir / "LOGO.MUX", solid_video(8, 2, 2, 1));
    write_file(dir / "HOST2.MUX", solid_video(8, 2, 2, 2));
    write_file(dir / "SBAE.MUX", solid_video(640, 480, 2, 3));
    write_file(dir / "ENTERING.MUX", solid_video(320, 200, 3, 9));
    const auto lists = app::resolve_videos(app::VideoEvent::intro, false, finder(dir));
    REQUIRE(lists.size() == 2);
    REQUIRE(lists[1].size() == 3);
    CHECK(lists[1].back() == dir / "ENTERING.MUX");

    // Skipping the videos before it (S) still leaves ENTERING, stretched to the 4:3 canvas; its end ends the intro.
    app::VideoPlayer player(lists);
    render::Framebuffer8 canvas({640, 480}, 7);
    REQUIRE(player.update(0, nullptr));
    player.skip_video(nullptr);  // LOGO
    for (int i = 0; i < 2; ++i) {
        REQUIRE(player.update(0, nullptr));
        player.skip_video(nullptr);  // HOST2, SBAE
    }
    REQUIRE(player.update(0, nullptr));
    CHECK(player.current_name().ends_with("ENTERING.MUX"));
    player.draw(canvas);
    CHECK(canvas.at({639, 479}) == 9);
    REQUIRE(player.update(2 * kFrameUs, nullptr));
    CHECK(player.current_frame() == 2);
    CHECK_FALSE(player.update(kFrameUs, nullptr));
    CHECK(player.finished());

    // Esc in the list before it ends only that list: ENTERING is skipped with its own list (as in NETMUX).
    app::VideoPlayer esc(lists);
    REQUIRE(esc.update(0, nullptr));
    esc.skip_list(nullptr);  // rest of list 1
    REQUIRE(esc.update(0, nullptr));
    esc.skip_list(nullptr);  // rest of list 2, including ENTERING
    CHECK_FALSE(esc.update(0, nullptr));
}

TEST_CASE("resolve_stages: the identification form runs between MUXS1 and MUXS2, as in the launcher",
          "[app][video][accred]") {
    const fs::path dir = temp_dir("stages");
    write_text(dir / "MUXS1.CFG", "a.mux\r\n");
    write_text(dir / "MUXS2H.CFG", "b.mux\r\n");
    write_file(dir / "A.MUX", solid_video(8, 2, 1, 1));
    write_file(dir / "B.MUX", solid_video(8, 2, 1, 1));
    const auto stages = app::resolve_stages(app::VideoEvent::intro, true, finder(dir));
    REQUIRE(stages.size() == 3);
    CHECK_FALSE(stages[0].form);
    CHECK(stages[0].videos == std::vector<fs::path>{dir / "A.MUX"});
    CHECK(stages[1].form);
    CHECK(stages[1].videos.empty());
    CHECK_FALSE(stages[2].form);
    CHECK(stages[2].videos == std::vector<fs::path>{dir / "B.MUX"});
    // A missing first list: the form still comes first; the game-end videos have no form.
    fs::remove(dir / "MUXS1.CFG");
    const auto without = app::resolve_stages(app::VideoEvent::intro, true, finder(dir));
    REQUIRE(without.size() == 2);
    CHECK(without[0].form);
    CHECK(app::resolve_stages(app::VideoEvent::game_won, false, finder(dir)).empty());
    CHECK(app::resolve_stages(app::VideoEvent::intro, false, {}).empty());
    const auto names = app::video_list_names(app::VideoEvent::intro, false);
    CHECK_FALSE(names[0].form_before);
    CHECK(names[1].form_before);
}
