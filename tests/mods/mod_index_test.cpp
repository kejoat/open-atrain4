// Online mod index (design docs/design/mod-index.md): index format, minisign files, URL rules, and the whole client
// pipeline against a local file:// index in a temporary folder (no network). No Ed25519 library is linked yet (D12),
// so the pipeline runs with a test-only SignatureBackend (a keyed hash standing in for Ed25519/BLAKE2b) and a key pair
// generated in the test; the production default backend must refuse everything.
#include "oa4/mods/mod_index.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "mod_test_util.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/mods/index_client.hpp"
#include "oa4/mods/minisign.hpp"

namespace fs = std::filesystem;
using namespace oa4::mods;
using oa4::test::mod_json;
using oa4::test::ModTempDir;
using oa4::test::ZipBuilder;

namespace {

std::span<const std::uint8_t> bytes_of(std::string_view s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

std::array<std::uint8_t, 64> two_hashes(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) {
    oa4::Sha256 h;
    h.update(a);
    h.update(b);
    const auto first = h.finish();
    h.update(b);
    h.update(a);
    const auto second = h.finish();
    std::array<std::uint8_t, 64> out{};
    std::ranges::copy(first, out.begin());
    std::ranges::copy(second, out.begin() + 32);
    return out;
}

// Test double for Ed25519/BLAKE2b: "signature" = keyed hash of (public key, message). Not a signature scheme; it only
// lets the tests drive every branch of the pipeline until the real backend exists (D12).
class TestBackend final : public SignatureBackend {
public:
    [[nodiscard]] Blake2b512 blake2b512(std::span<const std::uint8_t> data) const override {
        return two_hashes(bytes_of("blake2b"), data);
    }
    [[nodiscard]] bool ed25519_verify(const Ed25519Signature& signature, std::span<const std::uint8_t> message,
                                      const Ed25519PublicKey& key) const override {
        return signature == two_hashes(key, message);
    }
    [[nodiscard]] static Ed25519Signature sign(const Ed25519PublicKey& key, std::span<const std::uint8_t> message) {
        return two_hashes(key, message);
    }
};

MinisignPublicKey generate_key(std::uint32_t seed) {
    std::mt19937 rng(seed);
    MinisignPublicKey k;
    for (auto& b : k.key_id) {
        b = static_cast<std::uint8_t>(rng());
    }
    for (auto& b : k.key) {
        b = static_cast<std::uint8_t>(rng());
    }
    return k;
}

std::string sign_text(const MinisignPublicKey& key, std::string_view data, std::string_view file = "index.json") {
    const TestBackend backend;
    MinisignSignature sig;
    sig.key_id = key.key_id;
    const auto digest = backend.blake2b512(bytes_of(data));
    sig.signature = TestBackend::sign(key.key, digest);
    sig.trusted_comment = std::format("timestamp:1767225600\tfile:{}\thashed", file);
    std::vector<std::uint8_t> global(sig.signature.begin(), sig.signature.end());
    global.insert(global.end(), sig.trusted_comment.begin(), sig.trusted_comment.end());
    sig.global_signature = TestBackend::sign(key.key, global);
    return format_minisign_signature(sig, "signature from the test key");
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    REQUIRE(f.good());
}

std::string read_file(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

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

// A folder that serves as a local index: packages + index.json + signature, written by the test.
struct LocalIndex {
    ModTempDir tmp{"index"};
    fs::path repo = tmp.path() / "repo";
    fs::path mods = tmp.path() / "mods";
    fs::path cache = tmp.path() / "cache";
    MinisignPublicKey key = generate_key(42);
    TestBackend backend;
    FileFetcher fetcher;
    ModIndex index{.format = 1, .name = "Local", .sequence = 1, .generated = 1000, .expires = {}, .mods = {}};

    LocalIndex() {
        fs::create_directories(repo);
        fs::create_directories(mods);
    }

    // Writes a package zip into the repo and lists it in the index.
    void add(std::string_view id, std::string_view version, std::string_view game = "*") {
        const std::string file = std::format("{}-{}.zip", id, version);
        ZipBuilder()
            .add("mod.json", mod_json(id, version, std::format(R"("game":"{}")", game)))
            .add("README", std::format("{} {}", id, version))
            .write(repo / file);
        const auto package = read_package(repo / file, {});
        REQUIRE(package.ok());
        const std::string data = read_file(repo / file);
        IndexVersion iv{.version = v(version),
                        .url = file,
                        .sha256 = oa4::sha256_hex(std::string_view(data)),
                        .size = data.size(),
                        .game = *VersionRange::parse(game),
                        .package_hash = package.hash};
        IndexMod* mod = nullptr;
        for (auto& m : index.mods) {
            if (m.id == id) {
                mod = &m;
            }
        }
        if (mod == nullptr) {
            index.mods.push_back({.id = std::string{id},
                                  .name = {.texts = {{"de", "Name"}, {"en", "Name"}}},
                                  .description = {.texts = {{"de", "Beschreibung"}, {"en", "Description"}}},
                                  .authors = {"Test"},
                                  .license = "MIT",
                                  .homepage = {},
                                  .versions = {}});
            mod = &index.mods.back();
        }
        mod->versions.insert(mod->versions.begin(), iv);
    }

    // Writes index.json and its signature (signed with `signer`).
    void publish(const MinisignPublicKey* signer = nullptr) {
        const std::string text = write_mod_index(index);
        write_file(repo / "index.json", text);
        write_file(repo / "index.json.minisig", sign_text(signer != nullptr ? *signer : key, text));
    }

    [[nodiscard]] IndexClientConfig config(std::int64_t now = 2000) {
        return {.url = path_to_file_url(repo / "index.json"),
                .keys = {key},
                .backend = &backend,
                .fetcher = &fetcher,
                .cache_dir = cache,
                .now = now};
    }
};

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
    const auto key = generate_key(7);
    const std::string pub = format_minisign_public_key(key, "minisign public key");
    std::string e;
    const auto parsed = parse_minisign_public_key(pub, e);
    REQUIRE(parsed.has_value());
    CHECK(parsed->key_id == key.key_id);
    CHECK(parsed->key == key.key);
    // The base64 line alone works too (configuration field), CRLF line ends as well.
    CHECK(parse_minisign_public_key(pub.substr(pub.find('\n') + 1), e).has_value());
    const std::string sig_text = sign_text(key, "data");
    std::string crlf;
    for (const char c : sig_text) {
        crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
    }
    const auto sig = parse_minisign_signature(crlf, e);
    REQUIRE(sig.has_value());
    CHECK(sig->key_id == key.key_id);
    CHECK(sig->trusted_comment == "timestamp:1767225600\tfile:index.json\thashed");
    CHECK(key_id_text(key.key_id).size() == 16);

    // Legacy "Ed" signatures, bad base64, wrong line counts and oversized files are refused.
    std::string legacy = sig_text;
    const auto line2 = legacy.find('\n') + 1;
    auto raw = *base64_decode(legacy.substr(line2, legacy.find('\n', line2) - line2));
    raw[1] = 'd';
    legacy.replace(line2, legacy.find('\n', line2) - line2, base64_encode(bytes_of(raw)));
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
    const auto key = generate_key(1);
    const auto other = generate_key(2);
    const TestBackend backend;
    const std::array keys{key};
    std::string e;
    const std::string data = "index bytes";
    const auto sig = *parse_minisign_signature(sign_text(key, data), e);

    CHECK_FALSE(verify_minisign(bytes_of(data), sig, keys, &backend, "index.json").has_value());
    // This build has no Ed25519 library: the production backend refuses everything (D12).
    CHECK(default_signature_backend() == nullptr);
    CHECK(builtin_index_keys().empty());
    CHECK(verify_minisign(bytes_of(data), sig, keys, default_signature_backend(), "index.json")->find("D12") !=
          std::string::npos);
    // Unknown key, changed data, changed trusted comment, signature of another file.
    const std::array others{other};
    CHECK(verify_minisign(bytes_of(data), sig, others, &backend, "index.json")->find("unknown key") !=
          std::string::npos);
    CHECK(verify_minisign(bytes_of("index bytez"), sig, keys, &backend, "index.json")->find("does not match") !=
          std::string::npos);
    auto changed = sig;
    changed.trusted_comment += " extra";
    CHECK(verify_minisign(bytes_of(data), changed, keys, &backend, "index.json")->find("trusted comment") !=
          std::string::npos);
    const auto foreign = *parse_minisign_signature(sign_text(key, data, "other.json"), e);
    CHECK(verify_minisign(bytes_of(data), foreign, keys, &backend, "index.json")->find("another file") !=
          std::string::npos);
    // "file:index.json.bak" is not "file:index.json".
    const auto prefix = *parse_minisign_signature(sign_text(key, data, "index.json.bak"), e);
    CHECK(verify_minisign(bytes_of(data), prefix, keys, &backend, "index.json").has_value());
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

    // Without the backend (this build) or without the key, the same index is refused.
    auto cfg = li.config();
    cfg.backend = nullptr;
    CHECK(refresh_index(cfg).error.find("D12") != std::string::npos);
    cfg = li.config();
    cfg.keys = {generate_key(99)};
    CHECK(refresh_index(cfg).error.find("unknown key") != std::string::npos);
    // HTTPS is not available yet; the fetcher says why.
    cfg = li.config();
    cfg.url = "https://example.org/index.json";
    CHECK(refresh_index(cfg).error.find("HTTPS") != std::string::npos);
}

TEST_CASE("the index client refuses tampering, rollback and expiry", "[mods][index][client][security]") {
    LocalIndex li;
    li.add("subsidy", "1.0.0");
    li.index.sequence = 5;
    li.publish();
    REQUIRE(refresh_index(li.config()).index.has_value());

    // Tampered index (signature no longer matches).
    {
        std::string text = read_file(li.repo / "index.json");
        text.replace(text.find("\"Local\""), 7, "\"Lokal\"");
        write_file(li.repo / "index.json", text);
        CHECK(refresh_index(li.config()).error.find("does not match") != std::string::npos);
    }
    // Signed with another key.
    const auto stranger = generate_key(1234);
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
        std::string text = read_file(li.cache / "index.json");
        text.replace(text.find("\"Local\""), 7, "\"Lokal\"");
        write_file(li.cache / "index.json", text);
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
    // Another URL starts without rollback state.
    auto cfg = li.config(2500);
    fs::copy_file(li.repo / "index.json", li.repo / "copy.json");
    write_file(li.repo / "copy.json.minisig", sign_text(li.key, read_file(li.repo / "copy.json"), "copy.json"));
    cfg.url = path_to_file_url(li.repo / "copy.json");
    CHECK(load_cached_index(cfg).error == "no cached index for this URL");
    CHECK(refresh_index(cfg).index.has_value());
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
    write_file(li.mods / "subsidy_dev" / "mod.json", mod_json("subsidy", "0.1.0"));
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
    const std::string original = read_file(li.repo / "subsidy-1.0.0.zip");
    std::string changed = original;
    changed.back() = static_cast<char>(changed.back() ^ 1);
    write_file(li.repo / "subsidy-1.0.0.zip", changed);
    CHECK(install(good).error.find("SHA-256") != std::string::npos);
    // Larger than the index says: the transfer stops at the size.
    write_file(li.repo / "subsidy-1.0.0.zip", original + "x");
    CHECK(install(good).error.find("larger") != std::string::npos);
    write_file(li.repo / "subsidy-1.0.0.zip", original);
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
    const std::string bad = read_file(li.repo / "bad.zip");
    IndexVersion rejected = good;
    rejected.url = "bad.zip";
    rejected.sha256 = oa4::sha256_hex(std::string_view(bad));
    rejected.size = bad.size();
    rejected.package_hash.clear();
    CHECK(install(rejected).error.find("rejected") != std::string::npos);
    CHECK(mods_empty());

    // A different file with the target name is never overwritten.
    write_file(li.mods / "subsidy-1.0.0.zip", "not a zip");
    CHECK(install(good).error.find("already exists") != std::string::npos);
    CHECK(read_file(li.mods / "subsidy-1.0.0.zip") == "not a zip");
}
