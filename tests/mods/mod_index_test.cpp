// Online mod index (design docs/design/mod-index.md): index format, minisign files, URL rules, and the whole client
// pipeline against a local file:// index in a temporary folder (no network), with real Ed25519 keys generated in the
// test (libsodium, D12).
#include "oa4/mods/mod_index.hpp"

#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <vector>

#include "index_test_util.hpp"
#include "mod_test_util.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/mods/index_client.hpp"
#include "oa4/mods/minisign.hpp"

namespace fs = std::filesystem;
using namespace oa4::mods;
using oa4::test::generate_key;
using oa4::test::LocalIndex;
using oa4::test::mod_json;
using oa4::test::ModTempDir;
using oa4::test::read_text_file;
using oa4::test::sign_text;
using oa4::test::span_of;
using oa4::test::TestKey;
using oa4::test::write_text_file;
using oa4::test::ZipBuilder;

namespace {

Semver v(std::string_view text) {
    return *parse_semver(text);
}

const char* const kValidIndex = R"({
  "format": 1, "name": "Test", "sequence": 3, "generated": 100, "expires": 200,
  "mods": [{
    "id": "subsidy", "name": {"de": "Zuschuss", "en": "Subsidy"}, "description": {"de": "Text", "en": "Text"},
    "authors": ["A"], "license": "MIT", "homepage": "https://example.org/x",
    "versions": [
      {"version": "1.0.0", "url": "subsidy-1.0.0.zip", "sha256": "0000000000000000000000000000000000000000000000000000000000000000", "size": 10, "game": "*"},
      {"version": "1.2.0", "url": "https://example.org/subsidy-1.2.0.zip", "sha256": "1111111111111111111111111111111111111111111111111111111111111111", "size": 20, "game": ">=9.0.0"}
    ]
  }]
})";

}  // namespace

TEST_CASE("index.json is parsed, validated and written back", "[mods][index]") {
    const auto r = parse_mod_index(kValidIndex);
    INFO((r.errors.empty() ? std::string{} : r.errors.front()));
    REQUIRE(r.ok());
    const ModIndex& index = *r.index;
    CHECK(index.sequence == 3);
    CHECK(index.expires == 200);
    REQUIRE(index.mods.size() == 1);
    const IndexMod& m = index.mods[0];
    CHECK(m.name.get("de") == "Zuschuss");
    REQUIRE(m.versions.size() == 2);
    CHECK(m.versions[0].version == v("1.2.0"));  // newest first
    // 1.2.0 needs OpenA4 >= 9: the newest version for an older game is 1.0.0.
    CHECK(newest_compatible(m, v("1.0.0"))->version == v("1.0.0"));
    CHECK(newest_compatible(m, v("9.1.0"))->version == v("1.2.0"));

    const auto again = parse_mod_index(write_mod_index(index));
    REQUIRE(again.ok());
    CHECK(write_mod_index(*again.index) == write_mod_index(index));
}

TEST_CASE("index.json errors name the property", "[mods][index][security]") {
    const auto errors = [](std::string text) {
        const auto r = parse_mod_index(text);
        CHECK_FALSE(r.index.has_value());
        std::string all;
        for (const auto& e : r.errors) {
            all += e + "\n";
        }
        return all;
    };
    const auto replace = [](std::string text, std::string_view from, std::string_view to) {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    };
    const std::string base = kValidIndex;
    CHECK(errors(replace(base, "\"format\": 1", "\"format\": 2")).find("/format") != std::string::npos);
    CHECK(errors(replace(base, "\"sequence\": 3", "\"sequence\": 3, \"extra\": 1")).find("/extra: unknown") !=
          std::string::npos);
    CHECK(errors(replace(base, "\"expires\": 200", "\"expires\": 50")).find("/expires") != std::string::npos);
    CHECK(errors(replace(base, "\"url\": \"subsidy-1.0.0.zip\"", "\"url\": \"../x.zip\"")).find("/versions/0/url") !=
          std::string::npos);
    CHECK(errors(replace(base, "\"url\": \"subsidy-1.0.0.zip\"", "\"url\": \"http://x/a.zip\"")).find("/url") !=
          std::string::npos);
    CHECK(errors(replace(base, "\"sha256\": \"0000", "\"sha256\": \"ABCD")).find("/sha256") != std::string::npos);
    CHECK(errors(replace(base, "\"size\": 10", "\"size\": 0")).find("/size") != std::string::npos);
    CHECK(errors(replace(base, "\"version\": \"1.2.0\"", "\"version\": \"1.0.0\"")).find("listed twice") !=
          std::string::npos);
    CHECK(errors(replace(base, "\"id\": \"subsidy\"", "\"id\": \"opena4\"")).find("/mods/0/id") != std::string::npos);
    CHECK(errors("[1,2]").find("not an object") != std::string::npos);
    CHECK(errors("{\"a\":1,\"a\":2}").find("JSON") != std::string::npos);
    CHECK(errors(std::string(kMaxIndexBytes + 1, ' ')).find("bytes") != std::string::npos);
}

TEST_CASE("package URLs resolve against the index URL, file:// only for a local index", "[mods][index][security]") {
    std::string e;
    CHECK(resolve_package_url("https://h.org/mods/index.json", "a/b-1.0.0.zip", e) ==
          "https://h.org/mods/a/b-1.0.0.zip");
    CHECK(resolve_package_url("file:///C:/m/index.json", "b.zip", e) == "file:///C:/m/b.zip");
    CHECK(resolve_package_url("https://h.org/index.json", "https://cdn.org/b.zip", e) == "https://cdn.org/b.zip");
    CHECK(resolve_package_url("file:///C:/m/index.json", "file:///D:/b.zip", e) == "file:///D:/b.zip");
    // A remote index must never make the game read local files.
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "file:///C:/Windows/win.ini", e));
    CHECK(e.find("file://") != std::string::npos);
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "../b.zip", e));
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "a/./b.zip", e));
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "/b.zip", e));
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "b%2e.zip", e));
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "http://h.org/b.zip", e));
    CHECK_FALSE(resolve_package_url("http://h.org/index.json", "b.zip", e));
    CHECK_FALSE(resolve_package_url("https://h.org/index.json", "https:///b.zip", e));
}

TEST_CASE("file:// URLs map to local paths and back", "[mods][index]") {
    const ModTempDir tmp("url");
    const fs::path file = tmp.path() / "a b%" / "index.json";
    const std::string url = path_to_file_url(file);
    CHECK(url.starts_with("file:///"));
    CHECK(url.find(' ') == std::string::npos);
    std::string e;
    const auto back = file_url_to_path(url, e);
    REQUIRE(back.has_value());
    CHECK(back->lexically_normal() == fs::absolute(file).lexically_normal());
    CHECK_FALSE(file_url_to_path("file://server/share/index.json", e));
    CHECK_FALSE(file_url_to_path("file:///C:/x%0a.json", e));
    CHECK_FALSE(file_url_to_path("file:///C:/x%zz.json", e));
    CHECK_FALSE(file_url_to_path("https://x/index.json", e));
    CHECK(url_file_name("https://h.org/a/index.json") == "index.json");
}

TEST_CASE("minisign files are parsed and written", "[mods][index][signature]") {
    const auto key = generate_key();
    const std::string pub = format_minisign_public_key(key.pub, "minisign public key");
    std::string e;
    const auto parsed = parse_minisign_public_key(pub, e);
    REQUIRE(parsed.has_value());
    CHECK(parsed->key_id == key.pub.key_id);
    CHECK(parsed->key == key.pub.key);
    // The base64 line alone works too (configuration field), CRLF line ends as well.
    CHECK(parse_minisign_public_key(pub.substr(pub.find('\n') + 1), e).has_value());
    const std::string sig_text = sign_text(key, "data");
    std::string crlf;
    for (const char c : sig_text) {
        crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
    }
    const auto sig = parse_minisign_signature(crlf, e);
    REQUIRE(sig.has_value());
    CHECK(sig->key_id == key.pub.key_id);
    CHECK(sig->trusted_comment == "timestamp:1767225600\tfile:index.json\thashed");
    CHECK(key_id_text(key.pub.key_id).size() == 16);

    // Legacy "Ed" signatures, bad base64, wrong line counts and oversized files are refused.
    std::string legacy = sig_text;
    const auto line2 = legacy.find('\n') + 1;
    auto raw = *base64_decode(legacy.substr(line2, legacy.find('\n', line2) - line2));
    raw[1] = 'd';
    legacy.replace(line2, legacy.find('\n', line2) - line2, base64_encode(span_of(raw)));
    CHECK_FALSE(parse_minisign_signature(legacy, e));
    CHECK(e.find("legacy") != std::string::npos);
    CHECK_FALSE(parse_minisign_signature("untrusted comment: x\n!!!!\ntrusted comment: y\nAAAA\n", e));
    CHECK_FALSE(parse_minisign_signature("untrusted comment: x\n", e));
    CHECK_FALSE(parse_minisign_signature(std::string(kMaxSignatureFileBytes + 1, 'A'), e));
    CHECK_FALSE(parse_minisign_public_key("RWQ=", e));
    CHECK(base64_decode("QQ==") == "A");
    CHECK_FALSE(base64_decode("Q==="));
    CHECK_FALSE(base64_decode("QQ=A"));
}

TEST_CASE("signature verification fails closed", "[mods][index][signature][security]") {
    const TestKey key = generate_key();
    const TestKey other = generate_key();
    const SignatureBackend* backend = default_signature_backend();
    REQUIRE(backend != nullptr);  // libsodium (D12)
    const std::array keys{key.pub};
    std::string e;
    const std::string data = "index bytes";
    const auto sig = *parse_minisign_signature(sign_text(key, data), e);

    CHECK_FALSE(verify_minisign(span_of(data), sig, keys, backend, "index.json").has_value());
    // Without a backend nothing is accepted; no key is built in (no hosting, D4).
    CHECK(verify_minisign(span_of(data), sig, keys, nullptr, "index.json")->find("not available") != std::string::npos);
    CHECK(builtin_index_keys().empty());
    // Unknown key, changed data, changed trusted comment, signature of another file.
    const std::array others{other.pub};
    CHECK(verify_minisign(span_of(data), sig, others, backend, "index.json")->find("unknown key") != std::string::npos);
    CHECK(verify_minisign(span_of("index bytez"), sig, keys, backend, "index.json")->find("does not match") !=
          std::string::npos);
    auto changed = sig;
    changed.trusted_comment += " extra";
    CHECK(verify_minisign(span_of(data), changed, keys, backend, "index.json")->find("trusted comment") !=
          std::string::npos);
    const auto foreign = *parse_minisign_signature(sign_text(key, data, "other.json"), e);
    CHECK(verify_minisign(span_of(data), foreign, keys, backend, "index.json")->find("another file") !=
          std::string::npos);
    // "file:index.json.bak" is not "file:index.json".
    const auto prefix = *parse_minisign_signature(sign_text(key, data, "index.json.bak"), e);
    CHECK(verify_minisign(span_of(data), prefix, keys, backend, "index.json").has_value());
    // The same key id with another public key (a forged key file): the Ed25519 check fails.
    MinisignPublicKey forged = other.pub;
    forged.key_id = key.pub.key_id;
    const std::array forged_keys{forged};
    CHECK(verify_minisign(span_of(data), sig, forged_keys, backend, "index.json")->find("does not match") !=
          std::string::npos);
    // A flipped bit anywhere in the signature or the global signature is refused.
    auto flipped = sig;
    flipped.signature[17] ^= 0x01;
    CHECK(verify_minisign(span_of(data), flipped, keys, backend, "index.json").has_value());
    flipped = sig;
    flipped.global_signature[40] ^= 0x80;
    CHECK(verify_minisign(span_of(data), flipped, keys, backend, "index.json").has_value());
}

TEST_CASE("a local file:// index is fetched, verified, cached and listed", "[mods][index][client]") {
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.add("later_mod", "1.0.0", ">=99.0.0");
    li.publish();

    const auto fresh = refresh_index(li.config());
    INFO(fresh.error);
    REQUIRE(fresh.index.has_value());
    CHECK_FALSE(fresh.index->from_cache);
    CHECK(fresh.index->index.mods.size() == 2);
    CHECK(fs::exists(li.cache / "index.json"));
    CHECK(fs::exists(li.cache / "index.json.minisig"));

    const auto cached = load_cached_index(li.config());
    REQUIRE(cached.index.has_value());
    CHECK(cached.index->from_cache);
    CHECK(cached.index->checked == 2000);

    const Catalog none = scan_mods_dir(li.mods, {});
    const auto offers = list_offers(cached.index->index, none, v("1.0.0"));
    REQUIRE(offers.size() == 2);
    CHECK(offers[0].state == OfferState::available);
    CHECK(offers[1].state == OfferState::incompatible);
    CHECK(offers[1].version == nullptr);

    // Without the backend or without the key, the same index is refused.
    auto cfg = li.config();
    cfg.backend = nullptr;
    CHECK(refresh_index(cfg).error.find("not available") != std::string::npos);
    cfg = li.config();
    cfg.keys = {generate_key().pub};
    CHECK(refresh_index(cfg).error.find("unknown key") != std::string::npos);
    // The file fetcher reads only file:// URLs.
    cfg = li.config();
    cfg.url = "https://example.org/index.json";
    CHECK(refresh_index(cfg).error.find("file://") != std::string::npos);
}

TEST_CASE("the index client refuses tampering, rollback and expiry", "[mods][index][client][security]") {
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.index.sequence = 5;
    li.publish();
    REQUIRE(refresh_index(li.config()).index.has_value());

    // Tampered index (signature no longer matches).
    {
        std::string text = read_text_file(li.repo / "index.json");
        text.replace(text.find("\"Local\""), 7, "\"Lokal\"");
        write_text_file(li.repo / "index.json", text);
        CHECK(refresh_index(li.config()).error.find("does not match") != std::string::npos);
    }
    // Signed with another key.
    const TestKey stranger = generate_key();
    li.publish(&stranger);
    CHECK(refresh_index(li.config()).error.find("unknown key") != std::string::npos);
    // Rollback: a validly signed older index after sequence 5 was seen.
    li.index.sequence = 4;
    li.publish();
    CHECK(refresh_index(li.config()).error.find("older") != std::string::npos);
    // Same sequence, different content.
    li.index.sequence = 5;
    li.index.name = "Changed";
    li.publish();
    CHECK(refresh_index(li.config()).error.find("same sequence") != std::string::npos);
    // The cache still holds sequence 5 and is verified again on load: tampering with it is noticed.
    REQUIRE(load_cached_index(li.config()).index.has_value());
    {
        std::string text = read_text_file(li.cache / "index.json");
        text.replace(text.find("\"Local\""), 7, "\"Lokal\"");
        write_text_file(li.cache / "index.json", text);
        CHECK(load_cached_index(li.config()).error.find("refused") != std::string::npos);
    }
    // Expired index: refused when fetched and when loaded from the cache.
    li.index.name = "Local";
    li.index.sequence = 6;
    li.index.expires = 3000;
    li.publish();
    REQUIRE(refresh_index(li.config(2999)).index.has_value());
    CHECK(refresh_index(li.config(3000)).error.find("expired") != std::string::npos);
    CHECK(load_cached_index(li.config(3001)).error.find("expired") != std::string::npos);
    // Another URL has no cached copy, but the same signed index is fine there (the key's state matches).
    auto cfg = li.config(2500);
    fs::copy_file(li.repo / "index.json", li.repo / "copy.json");
    write_text_file(li.repo / "copy.json.minisig",
                    sign_text(li.key, read_text_file(li.repo / "copy.json"), "copy.json"));
    cfg.url = path_to_file_url(li.repo / "copy.json");
    CHECK(load_cached_index(cfg).error == "no cached index for this URL");
    CHECK(refresh_index(cfg).index.has_value());
}

TEST_CASE("index: every index expires, at most 366 days after it was generated", "[mods][index][security]") {
    // Review M8.13 R9: without an expiry a mirror could serve a frozen index forever.
    const auto errors = [](std::string text) {
        const auto r = parse_mod_index(text);
        CHECK_FALSE(r.index.has_value());
        std::string all;
        for (const auto& e : r.errors) {
            all += e + "\n";
        }
        return all;
    };
    std::string text = kValidIndex;
    const auto at = text.find("\"expires\": 200,");
    REQUIRE(at != std::string::npos);
    CHECK(errors(std::string(text).erase(at, 15)).find("/expires: required") != std::string::npos);
    CHECK(errors(std::string(text).replace(at, 15, "\"expires\": 31622501,")).find("366 days") != std::string::npos);
    CHECK(parse_mod_index(std::string(text).replace(at, 15, "\"expires\": 31622500,")).ok());  // 100 + 366 days
}

TEST_CASE("index: the rollback state is kept per signing key, across URLs and a cleared cache",
          "[mods][index][client][security]") {
    // Review M8.13 R9: the highest sequence was remembered per URL in the cache only, so a new URL or a deleted
    // cache folder accepted an older (validly signed) index again.
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.index.sequence = 5;
    li.publish();
    REQUIRE(refresh_index(li.config()).index.has_value());
    REQUIRE(fs::exists(li.key_state));
    CHECK(read_text_file(li.key_state).find(key_id_text(li.key.pub.key_id)) != std::string::npos);
    const std::string five = read_text_file(li.repo / "index.json");

    fs::remove_all(li.cache);
    li.index.sequence = 4;
    li.publish();
    CHECK(refresh_index(li.config()).error.find("older than an index already seen from key") != std::string::npos);

    // Another URL with the same key: older is refused, equal must be the same bytes.
    auto other = li.config();
    other.url = path_to_file_url(li.repo / "other.json");
    fs::copy_file(li.repo / "index.json", li.repo / "other.json");
    write_text_file(li.repo / "other.json.minisig",
                    sign_text(li.key, read_text_file(li.repo / "other.json"), "other.json"));
    CHECK(refresh_index(other).error.find("older") != std::string::npos);
    li.index.sequence = 5;
    li.index.name = "Changed";
    const std::string changed = write_mod_index(li.index);
    write_text_file(li.repo / "other.json", changed);
    write_text_file(li.repo / "other.json.minisig", sign_text(li.key, changed, "other.json"));
    CHECK(refresh_index(other).error.find("same sequence 5 as an index already seen from key") != std::string::npos);
    write_text_file(li.repo / "other.json", five);
    write_text_file(li.repo / "other.json.minisig", sign_text(li.key, five, "other.json"));
    CHECK(refresh_index(other).index.has_value());

    // A newer index raises the state; a cache replaced by the older signed pair is refused when loaded.
    li.index.name = "Local";
    li.index.sequence = 5;
    li.publish();
    REQUIRE(refresh_index(li.config()).index.has_value());
    const fs::path saved = li.tmp.path() / "saved-cache";
    fs::copy(li.cache, saved);
    li.index.sequence = 6;
    li.publish();
    REQUIRE(refresh_index(li.config()).index.has_value());
    fs::remove_all(li.cache);
    fs::copy(saved, li.cache);
    CHECK(load_cached_index(li.config()).error.find("older than an index already seen from key") != std::string::npos);

    // A damaged state file is treated as none (with a warning), the URL cache rule still applies.
    write_text_file(li.key_state, "{not json");
    li.index.sequence = 3;
    li.publish();
    CHECK(refresh_index(li.config()).error.find("older than the index already seen") != std::string::npos);
}

TEST_CASE("index: an unreadable cached copy with the same sequence counts as no cache", "[mods][index][client]") {
    // Review M8.13 I2: the equal-sequence comparison silently passed when the cached index.json could not be read.
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.index.sequence = 5;
    li.publish();
    REQUIRE(refresh_index(li.config()).index.has_value());
    fs::remove(li.cache / "index.json");
    CHECK(refresh_index(li.config()).index.has_value());  // the same bytes: fine
    fs::remove(li.cache / "index.json");
    li.index.name = "Changed";
    li.publish();
    // No cached copy to compare with, but the key state still knows the bytes of sequence 5.
    CHECK(refresh_index(li.config()).error.find("same sequence 5 as an index already seen from key") !=
          std::string::npos);
}

TEST_CASE("index: a url: field in the signed trusted comment binds the index to its address",
          "[mods][index][signature][security]") {
    // Review M8.13 I1 (optional binding, checked when present).
    CHECK(trusted_comment_field("timestamp:1\tfile:index.json url:https://a.org/index.json", "url") ==
          "https://a.org/index.json");
    CHECK(trusted_comment_field("timestamp:1\tfile:index.json", "url") == std::nullopt);
    CHECK(trusted_comment_field("myurl:x url:y", "url") == "y");
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.publish(nullptr, "url:" + li.url());
    CHECK(refresh_index(li.config()).index.has_value());
    CHECK(load_cached_index(li.config()).index.has_value());
    li.index.sequence = 2;
    li.publish(nullptr, "url:https://elsewhere.example/index.json");
    CHECK(refresh_index(li.config()).error.find("binds the index to https://elsewhere.example/index.json") !=
          std::string::npos);
    // Without the field the index is valid at any address (mirrors).
    li.publish();
    CHECK(refresh_index(li.config()).index.has_value());
}

TEST_CASE("install removes only older zips of the mod and reports what it kept", "[mods][index][client][security]") {
    // Review M8.13 R8: every other zip of the same id was deleted, also a newer one the player had copied in.
    LocalIndex li;
    li.add("subsidy", "1.1.0");
    li.publish();
    const auto index = refresh_index(li.config());
    REQUIRE(index.index.has_value());
    const IndexMod& mod = *index.index->index.find("subsidy");
    ZipBuilder().add("mod.json", mod_json("subsidy", "1.0.0")).write(li.mods / "aaa-older.zip");
    ZipBuilder().add("mod.json", mod_json("subsidy", "2.0.0")).write(li.mods / "zzz-newer.zip");
    ZipBuilder()
        .add("mod.json", mod_json("subsidy", "1.1.0"))
        .add("README", "mine")
        .write(li.mods / "same-version.zip");
    ZipBuilder().add("mod.json", mod_json("other_mod", "0.1.0")).write(li.mods / "other.zip");
    const Catalog catalog = scan_mods_dir(li.mods, {});
    const auto older = older_zips(catalog, "subsidy", v("1.1.0"));
    REQUIRE(older.size() == 1);
    CHECK(older[0].filename() == "aaa-older.zip");

    const auto r = install_from_index(*index.index, mod, mod.versions[0], li.fetcher, li.mods, {}, &catalog);
    INFO(r.error);
    REQUIRE(r.ok());
    REQUIRE(r.removed.size() == 1);
    CHECK(r.removed[0].filename() == "aaa-older.zip");
    CHECK(r.kept.size() == 2);
    CHECK_FALSE(fs::exists(li.mods / "aaa-older.zip"));
    CHECK(fs::exists(li.mods / "zzz-newer.zip"));
    CHECK(fs::exists(li.mods / "same-version.zip"));
    CHECK(fs::exists(li.mods / "other.zip"));
    CHECK(r.package.location == li.mods / "subsidy-1.1.0.zip");

    // The caller's catalog is updated without a new scan and matches one.
    Catalog updated = catalog;
    update_catalog(updated, r.removed, r.package);
    const Catalog rescanned = scan_mods_dir(li.mods, {});
    REQUIRE(updated.entries.size() == rescanned.entries.size());
    for (std::size_t i = 0; i < updated.entries.size(); ++i) {
        CHECK(updated.entries[i].package.location == rescanned.entries[i].package.location);
        CHECK(updated.entries[i].status == rescanned.entries[i].status);
    }
}

TEST_CASE("index work stops when it is cancelled", "[mods][index][client]") {
    // Review M8.13 R10: the Mods window waited for work that ignored the cancel flag.
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.publish();
    const auto index = refresh_index(li.config());
    REQUIRE(index.index.has_value());
    std::atomic<bool> cancel{true};
    FileFetcher cancelled(&cancel);
    std::string sink;
    CHECK(cancelled.fetch(li.url(), kMaxIndexBytes, [&](std::span<const std::uint8_t> c) {
        sink.append(reinterpret_cast<const char*>(c.data()), c.size());
        return true;
    }) == "transfer cancelled");
    CHECK(sink.empty());
    const IndexMod& mod = *index.index->index.find("subsidy");
    const auto r = install_from_index(*index.index, mod, mod.versions[0], li.fetcher, li.mods,
                                      {.limits = {}, .originals = nullptr, .cancel = &cancel});
    CHECK(r.error == "cancelled");
    CHECK_FALSE(fs::exists(li.mods / "subsidy-1.0.0.zip"));
    const Package p =
        read_package(li.repo / "subsidy-1.0.0.zip", {.limits = {}, .originals = nullptr, .cancel = &cancel});
    CHECK_FALSE(p.ok());
}

TEST_CASE("install and update from a local index", "[mods][index][client]") {
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.publish();
    auto index = refresh_index(li.config());
    REQUIRE(index.index.has_value());
    const IndexMod& mod = *index.index->index.find("subsidy");

    const auto first = install_from_index(*index.index, mod, mod.versions[0], li.fetcher, li.mods, {});
    INFO(first.error);
    REQUIRE(first.ok());
    CHECK(first.installed == li.mods / "subsidy-1.0.0.zip");
    CHECK(fs::exists(first.installed));
    CHECK_FALSE(fs::exists(li.mods / ".download" / "subsidy-1.0.0.zip"));
    // Installing the same version again changes nothing.
    CHECK(install_from_index(*index.index, mod, mod.versions[0], li.fetcher, li.mods, {}).ok());
    // A manually copied older zip of the same mod.
    ZipBuilder().add("mod.json", mod_json("subsidy", "0.9.0")).write(li.mods / "aaa-old-subsidy.zip");

    li.add("subsidy", "1.1.0");
    li.index.sequence = 2;
    li.publish();
    index = refresh_index(li.config());
    REQUIRE(index.index.has_value());
    const IndexMod& mod2 = *index.index->index.find("subsidy");
    auto offers = list_offers(index.index->index, scan_mods_dir(li.mods, {}), v("1.0.0"));
    REQUIRE(offers.size() == 1);
    CHECK(offers[0].state == OfferState::update);
    CHECK(offers[0].version->version == v("1.1.0"));

    const auto update = install_from_index(*index.index, mod2, *offers[0].version, li.fetcher, li.mods, {});
    INFO(update.error);
    REQUIRE(update.ok());
    CHECK(fs::exists(li.mods / "subsidy-1.1.0.zip"));
    CHECK_FALSE(fs::exists(li.mods / "subsidy-1.0.0.zip"));
    CHECK_FALSE(fs::exists(li.mods / "aaa-old-subsidy.zip"));
    CHECK(update.removed.size() == 2);
    offers = list_offers(index.index->index, scan_mods_dir(li.mods, {}), v("1.0.0"));
    CHECK(offers[0].state == OfferState::installed);

    // A folder package of the same id is the author's copy: shown as such, never removed.
    fs::create_directories(li.mods / "subsidy_dev");
    write_text_file(li.mods / "subsidy_dev" / "mod.json", mod_json("subsidy", "0.1.0"));
    offers = list_offers(index.index->index, scan_mods_dir(li.mods, {}), v("1.0.0"));
    CHECK(offers[0].state == OfferState::folder);
    REQUIRE(install_from_index(*index.index, mod2, mod2.versions[0], li.fetcher, li.mods, {}).ok());
    CHECK(fs::exists(li.mods / "subsidy_dev" / "mod.json"));
}

TEST_CASE("install refuses packages that do not match the index", "[mods][index][client][security]") {
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.add("other", "1.0.0");
    li.publish();
    const auto index = refresh_index(li.config());
    REQUIRE(index.index.has_value());
    const auto install = [&](const IndexVersion& version, std::string_view id = "subsidy") {
        return install_from_index(*index.index, *index.index->index.find(id), version, li.fetcher, li.mods, {});
    };
    const IndexVersion good = index.index->index.find("subsidy")->versions[0];
    const auto mods_empty = [&] {
        for (const auto& e : fs::directory_iterator(li.mods)) {
            if (e.path().filename() != ".download" || !fs::is_empty(e.path())) {
                return false;
            }
        }
        return true;
    };

    // The file on the host was replaced after signing: wrong hash.
    const std::string original = read_text_file(li.repo / "subsidy-1.0.0.zip");
    std::string changed = original;
    changed.back() = static_cast<char>(changed.back() ^ 1);
    write_text_file(li.repo / "subsidy-1.0.0.zip", changed);
    CHECK(install(good).error.find("SHA-256") != std::string::npos);
    // Larger than the index says: the transfer stops at the size.
    write_text_file(li.repo / "subsidy-1.0.0.zip", original + "x");
    CHECK(install(good).error.find("larger") != std::string::npos);
    write_text_file(li.repo / "subsidy-1.0.0.zip", original);
    CHECK(mods_empty());

    // The index lists one mod but the package is another (a signed index with a wrong entry).
    IndexVersion swapped = index.index->index.find("other")->versions[0];
    CHECK(install(swapped, "subsidy").error.find("not what the index lists") != std::string::npos);
    // The package hash must match when listed.
    IndexVersion wrong_hash = good;
    wrong_hash.package_hash = std::string(64, 'a');
    CHECK(install(wrong_hash).error.find("package hash") != std::string::npos);
    // A rejected package (unsafe zip) never reaches the mods folder, even with a matching hash.
    ZipBuilder().add("mod.json", mod_json("subsidy", "1.0.0")).add("evil.exe", "MZ").write(li.repo / "bad.zip");
    const std::string bad = read_text_file(li.repo / "bad.zip");
    IndexVersion rejected = good;
    rejected.url = "bad.zip";
    rejected.sha256 = oa4::sha256_hex(std::string_view(bad));
    rejected.size = bad.size();
    rejected.package_hash.clear();
    CHECK(install(rejected).error.find("rejected") != std::string::npos);
    CHECK(mods_empty());

    // A different file with the target name is never overwritten.
    write_text_file(li.mods / "subsidy-1.0.0.zip", "not a zip");
    CHECK(install(good).error.find("already exists") != std::string::npos);
    CHECK(read_text_file(li.mods / "subsidy-1.0.0.zip") == "not a zip");
}
