// `mod validate` checks of HD art (D6 (b)) on a synthetic folder package.
#include "oa4/mods/art_check.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <string>
#include <vector>

#include "mod_test_util.hpp"
#include "oa4/formats/png.hpp"

namespace {

using namespace oa4;
using Bytes = std::vector<std::uint8_t>;

void write_bytes(const std::filesystem::path& path, const Bytes& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(file.good());
}

Bytes rgba_png(std::uint32_t w, std::uint32_t h, std::uint8_t alpha) {
    Bytes px;
    for (std::size_t i = 0; i < std::size_t{w} * h; ++i) {
        px.insert(px.end(), {10, 20, 30, alpha});
    }
    return formats::encode_png_rgba(w, h, px);
}

}  // namespace

TEST_CASE("mod validate: HD art layout and PNG rules", "[mods][hd]") {
    const test::ModTempDir dir("hd_art");
    const auto root = dir.path() / "hd_mod";
    test::write_text(root / "mod.json", test::mod_json("hd_mod"));
    write_bytes(root / "hd/2x/sprites/T01.X32/5.png", rgba_png(64, 4, 0));     // fine: transparent sprite
    write_bytes(root / "hd/3x/pictures/OVER05.256.png", rgba_png(6, 3, 255));  // fine (the size needs the data)
    write_bytes(root / "hd/2x/sprites/T01.X32/6.png", rgba_png(64, 4, 100));   // partial alpha
    write_bytes(root / "hd/4x/pictures/STOCK.256.png", rgba_png(6, 4, 255));   // 6 is no multiple of 4
    write_bytes(root / "hd/2x/fonts/ASC16L.M16.png", rgba_png(2, 2, 255));     // no HD fonts
    test::write_text(root / "hd/2x/pictures/BROKEN.256.png", "not a png");

    const mods::Package p = mods::read_package(root, {});
    INFO(test::errors_text(p));
    REQUIRE(p.ok());
    const std::vector<mods::PackageError> errors = mods::check_hd_art(p);
    std::string text;
    for (const auto& e : errors) {
        text += e.to_string() + "\n";
    }
    INFO(text);
    REQUIRE(errors.size() == 4);
    CHECK(errors[0].file == "hd/2x/fonts/ASC16L.M16.png");
    CHECK(errors[0].message.starts_with("not an HD art path"));
    CHECK(errors[1].file == "hd/2x/pictures/BROKEN.256.png");
    CHECK(errors[1].message.find("not a PNG") != std::string::npos);
    CHECK(errors[2].file == "hd/2x/sprites/T01.X32/6.png");
    CHECK(errors[2].message.starts_with("pixel (0, 0) has alpha 100"));
    CHECK(errors[3].file == "hd/4x/pictures/STOCK.256.png");
    CHECK(errors[3].message == "size 6 x 4 is not a multiple of the scale 4");
}
