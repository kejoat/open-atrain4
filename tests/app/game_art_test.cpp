// The game's cosmetic mod art (app/game_art.hpp) on the synthetic data folder and the synthetic mod of the viewer
// (own art, never game data): originals without mods, 1x replacements and HD art with the mod, in-place updates when
// the selection changes.
#include "oa4/app/game_art.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <vector>

#include "../test_tmp.hpp"
#include "assets.hpp"
#include "data_set.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/user_data.hpp"
#include "synthetic_data.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;

struct ArtFixture {
    ArtFixture() : root(oa4::test::unique_root("oa4-game-art-test")) {
        fs::remove_all(root);
        viewer::write_synthetic_data(root / "data");
        viewer::write_synthetic_mod(root / "mods" / "synthetic_art");
        fs::create_directories(root / "empty_mods");
        set = viewer::DataSet::scan(root / "data");
    }
    // The map sprites of the synthetic sheet (T01.X32, ids 0..63).
    std::vector<formats::Sprite> load_sprites(viewer::AssetCache& cache) const {
        std::vector<formats::Sprite> out;
        const formats::TileDirectory* dir = cache.tile_directory();
        const formats::SpriteSheet* sheet = cache.sheet(0);
        REQUIRE(dir != nullptr);
        REQUIRE(sheet != nullptr);
        for (std::size_t id = 0; id < formats::kSpritesPerSheet; ++id) {
            out.push_back(sheet->sprite(*dir, id));
        }
        return out;
    }
    fs::path root;
    viewer::DataSet set;
};

}  // namespace

TEST_CASE("game art: originals without mods, the mod's art with it, back again in place", "[app][mods][hd]") {
    ArtFixture fx;
    viewer::AssetCache cache(fx.set);
    std::vector<formats::Sprite> sprites = fx.load_sprites(cache);
    const std::vector<formats::Sprite> originals = sprites;
    app::GameArt art(fx.set, cache, sprites);
    int sprite_events = 0;
    art.on_sprites_changed([&] { ++sprite_events; });

    // No mods: the data folder's art, unchanged.
    art.apply_mods(nullptr);
    const formats::IndexedImage* test = art.picture("test.256");
    REQUIRE(test != nullptr);
    const viewer::LoadedImage loaded = viewer::load_image(*fx.set.find("TEST.256"));
    CHECK(test->pixels == loaded.image.pixels);
    const formats::Palette* plt0 = art.palette("PLT1.COL", 0);
    REQUIRE(plt0 != nullptr);
    CHECK(*plt0 == cache.palettes()[*cache.find_palette("PLT1.COL #0")].palette);
    CHECK(sprites[0].image.pixels == originals[0].image.pixels);
    CHECK(art.sprite_scales().empty());
    CHECK(art.picture_scales().empty());
    CHECK(art.hd_picture(*test, 2).image == nullptr);
    CHECK(sprite_events == 1);

    // An empty mods folder is the same.
    const app::GameMods none(fx.root / "empty_mods");
    art.apply_mods(&none);
    CHECK(art.stats().layers == 0);
    CHECK(test->pixels == loaded.image.pixels);

    // The synthetic mod: picture, palette bank 0 and sprite 0 replaced; sprite 1 rejected (wrong size, original kept).
    const app::GameMods mods(fx.root / "mods");
    art.apply_mods(&mods);
    CHECK(art.stats().layers == 1);
    CHECK(art.picture("TEST.256") == test);  // the same object, new pixels
    CHECK(test->pixels != loaded.image.pixels);
    CHECK(test->pixels[0] == 10);                                       // the mod's checkerboard
    const formats::Rgb grey = art.palette("PLT1.COL", 0)->colors[100];  // the mod's bank 0 is a grey ramp
    CHECK(grey.r == grey.g);
    CHECK(grey.g == grey.b);
    CHECK(*art.palette("PLT1.COL", 0) != cache.palettes()[*cache.find_palette("PLT1.COL #0")].palette);
    CHECK(art.palette("PLT1.COL", 0) == plt0);
    CHECK(sprites[0].image.pixels != originals[0].image.pixels);
    CHECK(sprites[1].image.pixels == originals[1].image.pixels);
    CHECK(art.stats().sprites == 1);
    CHECK(art.stats().pictures == 1);
    CHECK(art.rejected() >= 1);

    // HD art: sprites at 2x (and a broken 3x file), the picture at 2x in true colour.
    CHECK(art.sprite_scales() == std::vector<std::int32_t>{2, 3});
    CHECK(art.picture_scales() == std::vector<std::int32_t>{2});
    const render::HdSpriteSet* hd2 = art.hd_sprites(2);
    REQUIRE(hd2 != nullptr);
    REQUIRE(hd2->find(0) != nullptr);
    CHECK(hd2->find(0)->width == 64);
    CHECK(hd2->find(0)->true_colour());
    CHECK(hd2->find(1) == nullptr);
    CHECK(hd2->reference == art.palette("PLT1.COL", 3));
    const render::HdSpriteSet* hd3 = art.hd_sprites(3);
    REQUIRE(hd3 != nullptr);
    CHECK(hd3->find(0) == nullptr);  // wrong height: rejected
    CHECK(art.hd_sprites(4) == nullptr);
    const app::ArtSource::HdPicture pic = art.hd_picture(*test, 2);
    REQUIRE(pic.image != nullptr);
    CHECK(pic.image->width == 128);
    CHECK(pic.reference == art.palette("PLT1.COL", 3));
    const formats::IndexedImage other{test->width, test->height, test->pixels};
    CHECK(art.hd_picture(other, 2).image == nullptr);  // not one of the art's pictures

    // Selection off again: every object shows the original once more.
    const std::uint64_t gen = art.generation();
    art.apply_mods(&none);
    CHECK(art.generation() == gen + 1);
    CHECK(test->pixels == loaded.image.pixels);
    CHECK(*plt0 == cache.palettes()[*cache.find_palette("PLT1.COL #0")].palette);
    CHECK(sprites[0].image.pixels == originals[0].image.pixels);
    CHECK(art.hd_picture(*test, 2).image == nullptr);
    CHECK(sprite_events == 4);
}

TEST_CASE("game art: the player's selection decides which mods are mounted", "[app][mods]") {
    ArtFixture fx;
    viewer::AssetCache cache(fx.set);
    std::vector<formats::Sprite> sprites = fx.load_sprites(cache);
    app::GameArt art(fx.set, cache, sprites);
    app::ModChoices choices;
    choices.enabled = std::vector<std::string>{};  // nothing enabled
    const app::GameMods off(fx.root / "mods", "en", choices);
    art.apply_mods(&off);
    CHECK(art.stats().layers == 0);
    choices.enabled = std::vector<std::string>{"synthetic_art"};
    const app::GameMods on(fx.root / "mods", "en", choices);
    art.apply_mods(&on);
    CHECK(art.stats().layers == 1);
    CHECK(art.stats().sprites == 1);
}
