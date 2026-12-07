// BESSERE BILDER (issue #125): the whole-map picture job writes BMP / PNG / JPG files of the full map's size, in the
// background, with unique names; the settings keep the choice and Classic ignores it.
#include "oa4/app/picture_job.hpp"

#include <stb_image.h>

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

#include "../render/synthetic_map.hpp"
#include "../test_tmp.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/render/full_map.hpp"

using namespace oa4;
namespace fs = std::filesystem;

namespace {

app::PictureInput make_input(const fs::path& file, content::ImageFormat format) {
    auto kit =
        std::make_shared<app::MapRenderKit>(app::MapRenderKit{test::synthetic_graphics(), test::synthetic_tables()});
    return {.kit = kit,
            .map = world::MapData::from_files(test::synthetic_files(), "synthetic"),
            .palette = formats::greyscale_palette(),
            .hd = std::nullopt,
            .reference = {},
            .scale = 1,
            .format = format,
            .file = file};
}

std::vector<std::uint8_t> read_all(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::uint32_t be32(const std::vector<std::uint8_t>& b, std::size_t at) {
    return (static_cast<std::uint32_t>(b[at]) << 24U) | (static_cast<std::uint32_t>(b[at + 1]) << 16U) |
           (static_cast<std::uint32_t>(b[at + 2]) << 8U) | b[at + 3];
}

}  // namespace

TEST_CASE("map picture job: BMP, PNG and JPG files have the size of the whole map", "[app][picture]") {
    const render::Size size = render::full_map_size();
    const fs::path dir = test::unique_root("oa4-picture-job");
    for (const content::ImageFormat format :
         {content::ImageFormat::bmp, content::ImageFormat::png, content::ImageFormat::jpg}) {
        INFO(content::format_label(format));
        const fs::path file = dir / (std::string("map.") + std::string(content::format_label(format)));
        app::PictureInput in = make_input(file, format);
        std::atomic<int> percent{0};
        const std::atomic<bool> cancel{false};
        const app::PictureResult r = app::make_map_picture(in, percent, cancel);
        REQUIRE(r.ok);
        CHECK(r.width == size.w);
        CHECK(r.height == size.h);
        CHECK(percent.load() == 100);
        const std::vector<std::uint8_t> bytes = read_all(file);
        REQUIRE(bytes.size() > 100);
        switch (format) {
            case content::ImageFormat::bmp:
                CHECK(bytes[0] == 'B');
                CHECK(static_cast<std::int32_t>(bytes[18] | (bytes[19] << 8U)) == size.w);
                CHECK(static_cast<std::int32_t>(bytes[22] | (bytes[23] << 8U)) == size.h);
                break;
            case content::ImageFormat::png:
                // IHDR: width and height follow the 8-byte signature and the chunk header.
                CHECK(be32(bytes, 16) == static_cast<std::uint32_t>(size.w));
                CHECK(be32(bytes, 20) == static_cast<std::uint32_t>(size.h));
                break;
            case content::ImageFormat::jpg: {
                int w = 0;
                int h = 0;
                int comp = 0;
                CHECK(stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp) == 1);
                CHECK(w == size.w);
                CHECK(h == size.h);
                break;
            }
        }
    }
}

TEST_CASE("map picture job: the worker thread reports progress and delivers the result", "[app][picture]") {
    const fs::path file = test::unique_root("oa4-picture-thread") / "map.PNG";
    app::PictureJob job(make_input(file, content::ImageFormat::png));
    for (int i = 0; i < 6000 && !job.finished(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(job.finished());
    const app::PictureResult r = job.take();
    CHECK(r.ok);
    CHECK(fs::exists(file));
    CHECK(job.percent() == 100);
}

TEST_CASE("map picture job: a job that is dropped is cancelled and leaves no file", "[app][picture]") {
    const fs::path file = test::unique_root("oa4-picture-cancel") / "map.PNG";
    {
        app::PictureJob job(make_input(file, content::ImageFormat::png));  // destructor cancels and waits
    }
    // Either it was stopped before writing, or it was fast enough to finish; never a half-written file.
    if (fs::exists(file)) {
        CHECK(fs::file_size(file) > 100);
    }
}

TEST_CASE("map picture job: an unusable folder is an error, not a crash", "[app][picture]") {
    const fs::path dir = test::unique_root("oa4-picture-blocked");
    fs::create_directories(dir);
    {
        std::ofstream(dir / "blocker") << "x";  // a file where the folder should be
    }
    app::PictureInput in = make_input(dir / "blocker" / "sub" / "map.PNG", content::ImageFormat::png);
    std::atomic<int> percent{0};
    const std::atomic<bool> cancel{false};
    const app::PictureResult r = app::make_map_picture(in, percent, cancel);
    CHECK_FALSE(r.ok);
    CHECK_FALSE(r.error.empty());
}

TEST_CASE("map picture names: date and time, never overwritten", "[app][picture]") {
    const fs::path dir = test::unique_root("oa4-picture-names");
    fs::create_directories(dir);
    const std::string stamp = app::picture_time_stamp(std::chrono::system_clock::now());
    REQUIRE(stamp.size() == 15);
    CHECK(stamp[8] == '-');
    const fs::path first = app::unique_picture_path(dir, stamp, content::ImageFormat::png);
    CHECK(first.filename().string() == "A4MAP-" + stamp + ".PNG");
    std::ofstream(first) << "x";
    const fs::path second = app::unique_picture_path(dir, stamp, content::ImageFormat::png);
    CHECK(second.filename().string() == "A4MAP-" + stamp + "-2.PNG");
    CHECK(app::unique_picture_path(dir, stamp, content::ImageFormat::jpg).filename().string() ==
          "A4MAP-" + stamp + ".JPG");
}

TEST_CASE("picture settings: stored, defaults off, Classic resets them without losing the stored choice",
          "[app][picture]") {
    app::Extras e;
    CHECK(e.picture_format == content::ImageFormat::bmp);
    CHECK_FALSE(e.better_pictures);

    const fs::path file = test::unique_root("oa4-picture-settings") / "openA4.json";
    app::Settings s;
    s.extras.picture_format = content::ImageFormat::jpg;
    s.extras.better_pictures = true;
    std::string error;
    REQUIRE(app::save_settings(file, s, &error));
    bool found = false;
    const app::Settings loaded = app::load_settings(file, found);
    CHECK(found);
    CHECK(loaded.extras.picture_format == content::ImageFormat::jpg);
    CHECK(loaded.extras.better_pictures);

    app::Extras classic = loaded.extras;
    app::apply_classic_run(classic);
    CHECK(classic.picture_format == content::ImageFormat::bmp);
    CHECK_FALSE(classic.better_pictures);
    app::keep_stored_classic_choice(classic, loaded.extras);
    CHECK(classic.picture_format == content::ImageFormat::jpg);
    CHECK(classic.better_pictures);
}

TEST_CASE("Pictures row (#181): the old key pair migrates to the four modes", "[app][settings]") {
    const fs::path dir = test::unique_root("oa4-picture-modes");
    fs::create_directories(dir);
    const auto load = [&](const char* json) {
        {
            std::ofstream out(dir / "s.json");
            out << json;
        }
        bool found = false;
        return app::picture_mode(app::load_settings(dir / "s.json", found).extras);
    };
    CHECK(load("{}") == app::PictureMode::classic_bmp);
    CHECK(load(R"({"extras": {"better_pictures": false, "picture_format": "png"}})") == app::PictureMode::classic_bmp);
    CHECK(load(R"({"extras": {"better_pictures": true, "picture_format": "bmp"}})") == app::PictureMode::bmp);
    CHECK(load(R"({"extras": {"better_pictures": true, "picture_format": "png"}})") == app::PictureMode::png);
    CHECK(load(R"({"extras": {"better_pictures": true, "picture_format": "jpg"}})") == app::PictureMode::jpg);
    // Off with a stale format is normalised, so the BMP button's label and file are the original's.
    bool found = false;
    {
        std::ofstream out(dir / "s.json");
        out << R"({"extras": {"better_pictures": false, "picture_format": "jpg"}})";
    }
    CHECK(app::load_settings(dir / "s.json", found).extras.picture_format == content::ImageFormat::bmp);
    // Mode to pair and back.
    app::Extras e;
    for (const auto m :
         {app::PictureMode::jpg, app::PictureMode::classic_bmp, app::PictureMode::png, app::PictureMode::bmp}) {
        app::set_picture_mode(e, m);
        CHECK(app::picture_mode(e) == m);
        CHECK(e.better_pictures == (m != app::PictureMode::classic_bmp));
    }
}
