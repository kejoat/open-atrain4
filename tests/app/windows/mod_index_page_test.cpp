// The Online page of the Mods window (design docs/design/mod-index.md): off by default, nothing fetched without a
// click, URL and key entry, check and install through the worker against a local file:// index signed with a key
// generated in the test (no network).
#include "oa4/app/mod_index_page.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

#include "../../mods/index_test_util.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using oa4::app::OnlinePage;

app::OnlineEnv env_for(const test::LocalIndex& li) {
    return {.mods_dir = li.mods,
            .cache_dir = li.cache,
            .key_state_file = li.key_state,
            .backend = mods::default_signature_backend(),
            .now = [] { return std::int64_t{2000}; },
            .http = {}};
}

// Runs poll() until the worker is done (at most 20 s).
void finish(OnlinePage& page) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (page.busy() && std::chrono::steady_clock::now() < deadline) {
        page.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE_FALSE(page.busy());
}

std::string public_key_file(const test::TestKey& key) {
    return mods::format_minisign_public_key(key.pub, "minisign public key 1234");
}

}  // namespace

TEST_CASE("online page: off by default, refuses to fetch without URL and key", "[app][mods][index]") {
    test::LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.publish();
    OnlinePage page({}, app::Language::en, env_for(li), {});
    CHECK_FALSE(page.settings().enabled);
    CHECK(page.rows().empty());
    CHECK_FALSE(page.check());
    CHECK(page.message().find("off") != std::string::npos);
    CHECK_FALSE(page.busy());
    CHECK_FALSE(fs::exists(li.cache));  // nothing was fetched or cached
    // The details explain the option and the privacy note.
    std::string details;
    for (const auto& l : page.detail_lines(40)) {
        details += l + " ";
    }
    CHECK(details.find("IP") != std::string::npos);

    page.toggle_enabled();
    CHECK(page.take_settings_changed());
    CHECK_FALSE(page.check());
    CHECK(page.message().find("address") != std::string::npos);
    page.edit(OnlinePage::Field::url);
    page.paste(li.url() + "\n");
    page.finish_edit();
    CHECK(page.settings().url == li.url());
    CHECK_FALSE(page.check());
    CHECK(page.message().find("key") != std::string::npos);
    // A broken key is named.
    page.edit(OnlinePage::Field::key);
    page.type('x');
    page.finish_edit();
    CHECK_FALSE(page.check());
    CHECK(page.message().find("minisign") != std::string::npos);
}

TEST_CASE("online page: check, list, install and the cache on the next open", "[app][mods][index]") {
    test::LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.add("future_mod", "1.0.0", ">=99.0.0");
    li.publish();
    app::ModIndexSettings settings;
    {
        OnlinePage page(settings, app::Language::de, env_for(li), {});
        page.toggle_enabled();
        page.edit(OnlinePage::Field::url);
        for (const char c : li.url()) {
            page.type(c);
        }
        page.finish_edit();
        page.edit(OnlinePage::Field::key);
        page.paste(public_key_file(li.key));  // the whole .pub file: its key line is used
        page.finish_edit();
        REQUIRE(page.take_settings_changed());
        settings = page.settings();

        REQUIRE(page.check());
        CHECK_FALSE(page.check());  // busy
        finish(page);
        INFO(page.message());
        REQUIRE(page.rows().size() == 2);
        CHECK(page.rows()[0].state == mods::OfferState::available);
        CHECK(page.rows()[1].state == mods::OfferState::incompatible);
        CHECK(page.index_line().find("Local") != std::string::npos);

        page.select(1);
        CHECK_FALSE(page.install());  // no version for this game
        page.select(0);
        REQUIRE(page.install());
        finish(page);
        INFO(page.message());
        CHECK(page.take_installed());
        CHECK(fs::exists(li.mods / "subsidy-1.0.0.zip"));
        CHECK(page.rows()[0].state == mods::OfferState::installed);
        CHECK_FALSE(page.install());
    }
    // Next open: the verified cache is shown at once, without fetching (the repo may even be gone).
    fs::remove_all(li.repo);
    OnlinePage again(settings, app::Language::en, env_for(li), mods::scan_mods_dir(li.mods, {}));
    REQUIRE(again.rows().size() == 2);
    CHECK(again.rows()[0].state == mods::OfferState::installed);
    // Checking now fails (the index is gone) and says why; the shown list stays.
    REQUIRE(again.check());
    finish(again);
    CHECK(again.message().find("refused") != std::string::npos);
    CHECK(again.rows().size() == 2);
}

TEST_CASE("online page: an index signed by another key is refused", "[app][mods][index][security]") {
    test::LocalIndex li;
    li.add("subsidy", "1.0.0");
    const test::TestKey other = test::generate_key();
    li.publish(&other);
    app::ModIndexSettings settings{.enabled = true, .url = li.url(), .public_key = public_key_file(li.key)};
    OnlinePage page(settings, app::Language::en, env_for(li), {});
    REQUIRE(page.check());
    finish(page);
    CHECK(page.message().find("unknown key") != std::string::npos);
    CHECK(page.rows().empty());
    CHECK_FALSE(page.install());
}

TEST_CASE("online page: a new key or address is named with a warning", "[app][mods][index][security]") {
    // Review M8.13 I5.
    test::LocalIndex li;
    OnlinePage page({}, app::Language::en, env_for(li), {});
    page.toggle_enabled();
    page.edit(OnlinePage::Field::key);
    page.paste(public_key_file(li.key));
    page.finish_edit();
    const std::string id = mods::key_id_text(li.key.pub.key_id);
    CHECK(page.message().find("New key ID " + id) != std::string::npos);
    CHECK(page.message().find("publisher") != std::string::npos);
    CHECK(page.key_text().starts_with("ID " + id + " "));
    page.edit(OnlinePage::Field::url);
    page.paste(li.url());
    page.finish_edit();
    CHECK(page.message().find("trust") != std::string::npos);
}

TEST_CASE("online page: an update names the older zips it removes, before and after", "[app][mods][index]") {
    // Review M8.13 R8 / R10: the player is told what goes, and the list is updated without scanning the folder.
    test::LocalIndex li;
    li.add("subsidy", "1.1.0");
    li.publish();
    test::ZipBuilder().add("mod.json", test::mod_json("subsidy", "1.0.0")).write(li.mods / "old-subsidy.zip");
    test::ZipBuilder().add("mod.json", test::mod_json("subsidy", "3.0.0")).write(li.mods / "zz-newer-subsidy.zip");
    // The newer copy is listed last: the older one wins by name, so the index offers an update.
    const app::ModIndexSettings settings{.enabled = true, .url = li.url(), .public_key = public_key_file(li.key)};
    OnlinePage page(settings, app::Language::en, env_for(li), mods::scan_mods_dir(li.mods, {}));
    REQUIRE(page.check());
    finish(page);
    REQUIRE(page.rows().size() == 1);
    REQUIRE(page.rows()[0].state == mods::OfferState::update);
    page.select(0);
    std::string details;
    for (const auto& l : page.detail_lines(200)) {
        details += l + " ";
    }
    INFO(details);
    CHECK(details.find("THEN REMOVES: OLD-SUBSIDY.ZIP") != std::string::npos);  // in the game font's capitals
    CHECK(details.find("ZZ-NEWER") == std::string::npos);
    REQUIRE(page.install());
    finish(page);
    INFO(page.message());
    CHECK(page.message().find("Removed: old-subsidy.zip") != std::string::npos);
    CHECK(page.message().find("Not older, kept: zz-newer-subsidy.zip") != std::string::npos);
    CHECK_FALSE(fs::exists(li.mods / "old-subsidy.zip"));
    CHECK(fs::exists(li.mods / "zz-newer-subsidy.zip"));
    CHECK(page.take_installed());
}
