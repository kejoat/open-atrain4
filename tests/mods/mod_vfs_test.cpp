// Mods as VFS layers, mod texts and mod maps (M8.5), on synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../content/memory_layer.hpp"
#include "mod_test_util.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/mods/mod_maps.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/mods/vfs_layer.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using Bytes = std::vector<std::uint8_t>;
using test::bytes_of;
using test::MemoryLayer;

std::shared_ptr<MemoryLayer> layer(std::string id, std::map<std::string, Bytes> files) {
    return std::make_shared<MemoryLayer>(std::move(id), std::move(files));
}

formats::FmtRecord record(char type, std::vector<std::int32_t> numbers, std::string text) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.raw = std::string(1, type) + ",...," + text + ",";
    r.text = std::move(text);
    return r;
}

}  // namespace

TEST_CASE("mod packages as VFS layers, in load order", "[mods][vfs]") {
    const test::ModTempDir dir("vfs");
    test::write_text(dir.path() / "b_mod/mod.json", test::mod_json("b_mod"));
    test::write_text(dir.path() / "b_mod/pictures/X.256.png", "b");
    test::write_text(dir.path() / "a_mod/mod.json", test::mod_json("a_mod"));
    test::write_text(dir.path() / "a_mod/pictures/X.256.png", "a");
    test::write_text(dir.path() / "a_mod/maps/town/map.json", "{}");

    const mods::LoadedMods loaded(dir.path(), {.edition = {}, .enabled = std::vector<std::string>{"b_mod", "a_mod"}});
    REQUIRE(loaded.resolution().load_order_ids() == std::vector<std::string>{"b_mod", "a_mod"});
    content::Vfs vfs;
    vfs.mount(layer("base", {}));
    loaded.mount(vfs, content::kCosmeticContent);
    REQUIRE(vfs.size() == 3);
    const auto hit = vfs.find("pictures/x.256.png");
    REQUIRE(hit);
    CHECK(hit->layer->id() == "a_mod");  // last in load order wins
    CHECK(hit->layer->label().find("a_mod") != std::string::npos);
    Bytes out;
    CHECK_FALSE(vfs.read(*hit, out));
    CHECK(out == bytes_of("a"));
    CHECK_FALSE(vfs.find("maps/town/map.json"));  // game content, not mounted for it

    // A file changed on disk after the package was read no longer matches its hash.
    test::write_text(dir.path() / "a_mod/pictures/X.256.png", "changed");
    CHECK(vfs.read(*hit, out).has_value());
}

TEST_CASE("mod texts: merged in load order, checked and applied", "[mods][texts]") {
    content::Vfs vfs;
    vfs.mount(layer("base", {{"texts/en.json", bytes_of(R"({"fmt":{"0/0":"IGNORED"}})")}}));
    vfs.mount(layer("low", {{"texts/en.json", bytes_of(R"({"fmt":{"0/0":"LOW","0/1":"FIRST"},"mod":{"k":"LOW"}})")}}));
    vfs.mount(layer(
        "top", {{"texts/en.json", bytes_of(R"({"fmt":{"0/0":"TOP","0/2":"NO TEXT","0/1":"MUCH TOO LONG","5/0":"X",)"
                                           R"("bad":"X"},"messages":{"DIALH.TXT/1":"NEW","PNAME.TXT/0":)"
                                           R"("A VERY LONG SPEAKER TITLE THAT DOES NOT FIT","OTHER.TXT/0":"X"},)"
                                           R"("mod":{"k":"TOP","x":5},"extra":{}})")},
                {"texts/de.json", bytes_of("not json")}}));

    mods::ModTexts texts = mods::ModTexts::load(vfs, "en");
    const auto rejected_keys = [&] {
        std::vector<std::string> keys;
        for (const auto& r : texts.rejections()) {
            keys.push_back(r.key);
        }
        return keys;
    };
    // Load-time rejections: bad key form, non-string value, unknown file, unknown member.
    CHECK(rejected_keys() == std::vector<std::string>{"fmt/bad", "messages/OTHER.TXT/0", "mod/x", "extra"});
    REQUIRE(texts.mod_text("top", "k") != nullptr);
    CHECK(texts.mod_text("top", "k")->utf8 == "TOP");
    CHECK(texts.mod_text("low", "k")->utf8 == "LOW");
    CHECK(texts.mod_text("base", "k") == nullptr);

    formats::FmtWindow w;
    w.records = {record('D', {8, 9, 32, 13}, " TITLE"), record('6', {24, 60}, " HI"), record('M', {1, 2, 3, 4}, "")};
    formats::A4Fmt fmt({w});
    CHECK(texts.apply(fmt) == 1);
    CHECK(fmt.window(0).records[0].text == "TOP");  // top wins over low; box of 32 px holds 6 (the original)
    CHECK(fmt.window(0).records[0].raw == "D,...,TOP,");
    CHECK(fmt.window(0).records[1].text == " HI");  // "MUCH TOO LONG": 13 > 3
    const auto& rej = texts.rejections();
    REQUIRE(rej.size() == 7);
    CHECK(rej[4].key == "fmt/0/1");
    CHECK(rej[4].reason == "\"MUCH TOO LONG\" has 13 characters, the field holds 3");
    CHECK(rej[5].reason == "record type 'M' holds no text");
    CHECK(rej[6].reason.starts_with("A4.FMT has no record 0 in window 5"));
    CHECK(rej[6].layer.find("top") != std::string::npos);

    formats::MessageTable dial(formats::kDialRecordSize,
                               {{.prefix1 = 1, .prefix2 = 1, .text = "A"}, {.prefix1 = 0, .prefix2 = 0, .text = "B"}});
    CHECK(texts.apply("dialh.txt", dial) == 1);
    CHECK(dial.at(1).text == "NEW");
    CHECK(dial.at(1).prefix1 == 0);
    formats::MessageTable pname(formats::kPnameRecordSize, {{.prefix1 = 0, .prefix2 = 0, .text = "S"}});
    CHECK(texts.apply("PNAME.TXT", pname) == 0);
    CHECK(texts.rejections().back().reason.ends_with("a record of PNAME.TXT holds 31"));

    const mods::ModTexts de = mods::ModTexts::load(vfs, "de");
    REQUIRE(de.rejections().size() == 1);
    CHECK(de.rejections()[0].key.empty());
}

TEST_CASE("mod maps: map.json, reserved folder names and original map files", "[mods][maps]") {
    const Bytes original_mb(16, 7);
    mods::OriginalFiles originals;
    originals.add(original_mb.size(), sha256_hex(original_mb), {.edition = "de-cd", .path = "MAP03/MB.DAT"});

    content::Vfs vfs;
    vfs.mount(layer("base", {{"maps/MAP01/AV.DAT", bytes_of("orig")}}));
    vfs.mount(layer("m", {{"maps/Town/map.json",
                           bytes_of(R"({"name":{"de":"NEUSTADT","en":"NEW TOWN"},"description":{"en":"A test."},)"
                                    R"("scenario":3})")},
                          {"maps/Town/MB.DAT", Bytes(16, 1)},
                          {"maps/Town/AV.DAT", Bytes(8, 2)},
                          {"maps/Copy/map.json", bytes_of(R"({"name":{"en":"COPY"}})")},
                          {"maps/Copy/MB.DAT", original_mb},
                          {"maps/MAP02/map.json", bytes_of(R"({"name":{"en":"X"}})")},
                          {"maps/Bad/map.json", bytes_of(R"({"name":{"en":"X"},"scenario":11})")},
                          {"maps/Long/map.json", bytes_of(R"({"name":{"en":"A NAME FAR TOO LONG FOR THE LIST"}})")},
                          {"maps/NoName/map.json", bytes_of(R"({"scenario":1})")}}));

    const mods::ModMapScan scan = mods::find_mod_maps(vfs, &originals);
    REQUIRE(scan.maps.size() == 1);
    const mods::ModMap& town = scan.maps[0];
    CHECK(town.mod == "m");
    CHECK(town.folder == "Town");
    CHECK(town.scenario == 3);
    CHECK(town.name_in("de") == "NEUSTADT");
    CHECK(town.name_in("fr") == "NEUSTADT");  // falls back to the first language
    CHECK(town.description.at("en") == "A test.");
    CHECK(town.files.size() == 2);
    CHECK(town.files.at("MB.DAT") == Bytes(16, 1));

    REQUIRE(scan.rejected.size() == 5);
    const auto reason = [&](std::string_view folder) {
        for (const auto& r : scan.rejected) {
            if (r.folder == folder) {
                return r.reason;
            }
        }
        return std::string{"(not rejected)"};
    };
    CHECK(reason("Copy") ==
          "MB.DAT is the original game's file MAP03/MB.DAT (de-cd); a mod may only contain its own "
          "maps");
    CHECK(reason("MAP02").find("reserved") != std::string::npos);
    CHECK(reason("Bad") == "map.json: \"scenario\" is 11, expected a number 1..10");
    CHECK(reason("Long").find("at most 24") != std::string::npos);
    CHECK(reason("NoName") == "map.json: \"name\" is missing");

    // Without the original-file guard (tests only) the copy is accepted.
    CHECK(mods::find_mod_maps(vfs, nullptr).maps.size() == 2);
}
