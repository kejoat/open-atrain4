// Optional check against real CD images; skipped unless A4_TEST_IMAGES lists image paths separated by ';'.
// Never ships game data: the images stay on the developer's disk and only summaries are printed.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <iostream>
#include <sstream>

#include "oa4/formats/disc_image.hpp"
#include "oa4/formats/iso9660.hpp"

using namespace oa4::formats;

TEST_CASE("real images (A4_TEST_IMAGES)", "[formats][real]") {
    std::string env;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, "A4_TEST_IMAGES") == 0 && raw != nullptr) {
        env = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv("A4_TEST_IMAGES")) {  // NOLINT(concurrency-mt-unsafe)
        env = v;
    }
#endif
    if (env.empty()) {
        SKIP("A4_TEST_IMAGES not set");
    }
    std::stringstream list(env);
    std::string path;
    while (std::getline(list, path, ';')) {
        if (path.empty()) {
            continue;
        }
        INFO("image: " << path);
        const DiscImage image = open_disc_image(path);
        std::cout << "== " << path << ": " << image.tracks().size() << " tracks, " << image.total_sectors()
                  << " sectors\n";
        for (const Track& t : image.tracks()) {
            std::cout << "  track " << t.number << " " << to_string(t.mode) << " start " << t.start_lba << " length "
                      << t.length << " pregap " << t.pregap << " stride " << t.sector_size << "\n";
        }
        const Iso9660 fs = Iso9660::open(image);
        const auto root = fs.list("/");
        std::cout << "  volume '" << fs.volume_id() << "', " << root.size() << " root entries\n";
        REQUIRE_FALSE(root.empty());
        const IsoEntry* first_file = nullptr;
        std::size_t dirs = 0;
        for (const IsoEntry& e : root) {
            dirs += e.is_directory ? 1U : 0U;
            if (!e.is_directory && first_file == nullptr) {
                first_file = &e;
            }
        }
        std::cout << "  " << dirs << " directories; root: ";
        for (std::size_t i = 0; i < root.size() && i < 8; ++i) {
            std::cout << root[i].name << (root[i].is_directory ? "/" : "") << " ";
        }
        std::cout << "...";
        std::cout << "\n";
        REQUIRE(first_file != nullptr);
        const auto content = fs.read_file(*first_file);
        std::cout << "  read " << first_file->name << ": " << content.size() << " bytes\n";
        CHECK(content.size() == first_file->size);
        if (const Track* audio = [&]() -> const Track* {
                for (const Track& t : image.tracks()) {
                    if (t.is_audio()) {
                        return &t;
                    }
                }
                return nullptr;
            }()) {
            const auto pcm = image.read_audio(audio->number, 0, 4);
            CHECK(pcm.size() == 4U * kRawSectorSize);
        }
    }
}
