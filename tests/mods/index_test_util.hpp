#pragma once
// Test helpers for the mod index (design docs/design/mod-index.md): real Ed25519 key pairs made with libsodium in the
// test (as `minisign -G` would), minisign signatures of index files, and a local file:// index in a temporary folder.
// No network, no fixtures in the repo.
#include <sodium.h>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mod_test_util.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/mods/index_client.hpp"
#include "oa4/mods/minisign.hpp"
#include "oa4/mods/mod_index.hpp"

namespace oa4::test {

inline std::span<const std::uint8_t> span_of(std::string_view s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

// A minisign key pair: the public part as the game reads it, the secret key for signing in the test.
struct TestKey {
    mods::MinisignPublicKey pub{};
    std::array<std::uint8_t, crypto_sign_SECRETKEYBYTES> secret{};
};

inline TestKey generate_key() {
    REQUIRE(sodium_init() >= 0);
    TestKey k;
    crypto_sign_keypair(k.pub.key.data(), k.secret.data());
    randombytes_buf(k.pub.key_id.data(), k.pub.key_id.size());
    return k;
}

inline mods::Ed25519Signature ed25519_sign(const TestKey& key, std::span<const std::uint8_t> message) {
    mods::Ed25519Signature sig{};
    crypto_sign_detached(sig.data(), nullptr, message.data(), message.size(), key.secret.data());
    return sig;
}

// The text of `minisign -S -m <file>` for `data` (prehashed "ED" mode, default trusted comment).
// `extra` is appended to the trusted comment (e.g. "url:<address>", as `minisign -t` would write it).
inline std::string sign_text(const TestKey& key, std::string_view data, std::string_view file = "index.json",
                             std::string_view extra = {}) {
    mods::Blake2b512 digest{};
    crypto_generichash(digest.data(), digest.size(), span_of(data).data(), data.size(), nullptr, 0);
    mods::MinisignSignature sig;
    sig.key_id = key.pub.key_id;
    sig.signature = ed25519_sign(key, digest);
    sig.trusted_comment = std::format("timestamp:1767225600\tfile:{}\thashed", file);
    if (!extra.empty()) {
        sig.trusted_comment += std::format("\t{}", extra);
    }
    std::vector<std::uint8_t> global(sig.signature.begin(), sig.signature.end());
    global.insert(global.end(), sig.trusted_comment.begin(), sig.trusted_comment.end());
    sig.global_signature = ed25519_sign(key, global);
    return mods::format_minisign_signature(sig, "signature from the test key");
}

inline void write_text_file(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    REQUIRE(f.good());
}

inline std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// A folder that serves as a local index: packages + index.json + signature, written by the test.
struct LocalIndex {
    ModTempDir tmp{"index"};
    std::filesystem::path repo = tmp.path() / "repo";
    std::filesystem::path mods = tmp.path() / "mods";
    std::filesystem::path cache = tmp.path() / "cache";
    std::filesystem::path key_state = tmp.path() / "keys.json";  // outside the cache, as in the game
    TestKey key = generate_key();
    mods::FileFetcher fetcher;
    mods::ModIndex index{
        .format = 1, .name = "Local", .sequence = 1, .generated = 1000, .expires = 1000 + 30 * 86'400, .mods = {}};

    LocalIndex() {
        std::filesystem::create_directories(repo);
        std::filesystem::create_directories(mods);
    }

    // Writes a package zip into the repo and lists it in the index.
    void add(std::string_view id, std::string_view version, std::string_view game = "*") {
        const std::string file = std::format("{}-{}.zip", id, version);
        ZipBuilder()
            .add("mod.json", mod_json(id, version, std::format(R"("game":"{}")", game)))
            .add("README", std::format("{} {}", id, version))
            .write(repo / file);
        const auto package = mods::read_package(repo / file, {});
        REQUIRE(package.ok());
        const std::string data = read_text_file(repo / file);
        const mods::IndexVersion iv{.version = *mods::parse_semver(version),
                                    .url = file,
                                    .sha256 = sha256_hex(std::string_view(data)),
                                    .size = data.size(),
                                    .game = *mods::VersionRange::parse(game),
                                    .package_hash = package.hash};
        mods::IndexMod* mod = nullptr;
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

    // Writes index.json and its signature (signed with `signer`, default the index's key).
    void publish(const TestKey* signer = nullptr, std::string_view comment_extra = {}) {
        const std::string text = mods::write_mod_index(index);
        write_text_file(repo / "index.json", text);
        write_text_file(repo / "index.json.minisig",
                        sign_text(signer != nullptr ? *signer : key, text, "index.json", comment_extra));
    }

    [[nodiscard]] std::string url() const { return mods::path_to_file_url(repo / "index.json"); }

    [[nodiscard]] mods::IndexClientConfig config(std::int64_t now = 2000) {
        return {.url = url(),
                .keys = {key.pub},
                .backend = mods::default_signature_backend(),
                .fetcher = &fetcher,
                .cache_dir = cache,
                .now = now,
                .key_state_file = key_state};
    }
};

}  // namespace oa4::test
