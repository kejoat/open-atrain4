#pragma once
// Client side of the online mod index (design docs/design/mod-index.md sections 5 and 6): fetch index.json and its
// minisign signature, verify them, keep a verified copy in the cache with the rollback state, list what can be
// installed or updated, and install a package into the mods folder.
//
// Everything here runs only on a player action (the Mods window or the CLI); nothing starts by itself. Fetching goes
// through a Fetcher: HttpsFetcher (libcurl, D12) for https:// and file://, FileFetcher for file:// only. Every step
// logs in module "mods" (ADR 0003).

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/mods/minisign.hpp"
#include "oa4/mods/mod_index.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::mods {

class Fetcher {
public:
    // Receives the data in chunks; returning false aborts the transfer.
    using Sink = std::function<bool(std::span<const std::uint8_t>)>;

    Fetcher() = default;
    Fetcher(const Fetcher&) = delete;
    Fetcher& operator=(const Fetcher&) = delete;
    Fetcher(Fetcher&&) = delete;
    Fetcher& operator=(Fetcher&&) = delete;
    virtual ~Fetcher() = default;

    // Streams the resource at `url` into `sink`. More than `max_bytes` is an error (the transfer stops there).
    // Returns the reason on failure.
    [[nodiscard]] virtual std::optional<std::string> fetch(std::string_view url, std::uint64_t max_bytes,
                                                           const Sink& sink) = 0;
};

// file:// only (local tests, offline copies); anything else is refused. `cancel` (set from another thread) stops the
// read between two 64 KiB chunks.
class FileFetcher final : public Fetcher {
public:
    explicit FileFetcher(const std::atomic<bool>* cancel = nullptr) : cancel_(cancel) {}
    [[nodiscard]] std::optional<std::string> fetch(std::string_view url, std::uint64_t max_bytes,
                                                   const Sink& sink) override;

private:
    const std::atomic<bool>* cancel_;
};

// Limits of HttpsFetcher (design 5.2).
struct HttpOptions {
    long connect_timeout_s = 30;
    long low_speed_bytes = 1024;  // a transfer slower than this many bytes per second ...
    long low_speed_time_s = 60;   // ... for this long is aborted
    long total_timeout_s = 3600;  // whole transfer, also for 512 MiB packages on slow lines
    long max_redirects = 5;
    // Tests only: also plain http:// to 127.0.0.1 (the loopback test server; redirects then stay on http). The game
    // never sets it.
    bool allow_loopback_http = false;
    // Set from another thread to stop a running transfer within about a second (the Mods window closes).
    const std::atomic<bool>* cancel = nullptr;
};

// https:// through libcurl (owner decision D12) and file:// through FileFetcher. HTTPS only: TLS 1.2 or newer,
// certificate and host name verified against the system's certificates (Windows: schannel and the Windows store;
// Linux/macOS: OpenSSL with the system CA bundle), redirects only to https:// (at most 5), no cookies, no compressed
// transfer encodings, User-Agent "OpenA4", proxies from the usual environment variables. Only the 200 answer is
// accepted; more than `max_bytes` stops the transfer.
class HttpsFetcher final : public Fetcher {
public:
    explicit HttpsFetcher(HttpOptions options = {}) : options_(options) {}
    [[nodiscard]] std::optional<std::string> fetch(std::string_view url, std::uint64_t max_bytes,
                                                   const Sink& sink) override;

private:
    HttpOptions options_;
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct IndexClientConfig {
    std::string url{};                          // index.json; the signature is url + ".minisig"
    std::vector<MinisignPublicKey> keys{};      // trusted keys (built-in plus the player's own)
    const SignatureBackend* backend = nullptr;  // nullptr = every index is refused (fail-closed)
    Fetcher* fetcher = nullptr;
    std::filesystem::path cache_dir{};  // <user data>/cache/mod-index
    std::int64_t now = 0;               // Unix time, seconds (expiry check, cache time)
    // Highest sequence (and the hash of that index) seen per signing key (design 5.2). Kept outside the cache, so
    // switching the URL or clearing the cache does not reset the rollback state. Empty = <cache_dir>/keys.json.
    std::filesystem::path key_state_file{};
};

struct VerifiedIndex {
    ModIndex index{};
    std::string url{};
    std::int64_t checked = 0;  // when it was fetched (Unix time)
    bool from_cache = false;
};

struct IndexResult {
    std::optional<VerifiedIndex> index{};
    std::string error{};  // set when index is empty
};
// NOLINTEND(readability-redundant-member-init)

// Verifies index bytes against their signature text and parses them (design 4.1: the parser never sees unverified
// bytes). Also refuses an expired index, and one whose signed trusted comment binds it to another address: a
// "url:<address>" field must equal `index_url` (empty `index_url` = not checked, e.g. the CLI on a local file).
// `signer` receives the key id of the signature. Returns the reason on failure.
[[nodiscard]] std::optional<std::string> verify_index(std::span<const std::uint8_t> index_bytes,
                                                      std::string_view signature_text,
                                                      std::span<const MinisignPublicKey> keys,
                                                      const SignatureBackend* backend, std::string_view file_name,
                                                      std::string_view index_url, std::int64_t now, ModIndex& out,
                                                      MinisignKeyId* signer = nullptr);

// "Check": fetches index and signature, verifies them, applies the rollback rules (design 5.2: per signing key, a
// lower sequence than the highest seen is refused and an equal one must be the same bytes; the same against the
// cached index of the same URL) and replaces the cache. Never throws.
[[nodiscard]] IndexResult refresh_index(const IndexClientConfig& config);
// The cached index of config.url, verified again (expiry, and not older than the highest sequence seen from its key);
// an error when there is none.
[[nodiscard]] IndexResult load_cached_index(const IndexClientConfig& config);

enum class OfferState : std::uint8_t {
    available,     // not installed
    update,        // an older version is installed (as a zip)
    installed,     // same or newer version installed
    folder,        // installed as a folder (development copy): never touched
    incompatible,  // no version for this OpenA4 version
};

// NOLINTBEGIN(readability-redundant-member-init)
struct Offer {
    const IndexMod* mod = nullptr;
    const IndexVersion* version = nullptr;  // newest compatible, nullptr when incompatible
    OfferState state = OfferState::available;
    std::string installed_version{};  // empty when not installed
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] std::string_view to_string(OfferState state) noexcept;

// What the Mods window shows for each mod of the index, in index order.
[[nodiscard]] std::vector<Offer> list_offers(const ModIndex& index, const Catalog& installed,
                                             const Semver& game_version);

// NOLINTBEGIN(readability-redundant-member-init)
struct InstallResult {
    std::filesystem::path installed{};             // <mods>/<id>-<version>.zip
    Package package{};                             // the installed package (for update_catalog)
    std::vector<std::filesystem::path> removed{};  // older zips of the same id (deleted)
    std::vector<std::filesystem::path> kept{};     // other zips of the same id that are not older (left alone)
    std::string error{};
    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};
// NOLINTEND(readability-redundant-member-init)

// The zip packages of mod `id` in `installed` with a version lower than `version`: what an install of `version`
// removes (shown to the player before and after). Folders are never listed.
[[nodiscard]] std::vector<std::filesystem::path> older_zips(const Catalog& installed, std::string_view id,
                                                            const Semver& version);

// Downloads one version of a mod of a verified index into the mods folder (design 5.3): download into
// <mods>/.download, size + SHA-256 check, read_package with `options` (zip rules, limits, original-file guard,
// manifest), id/version/package_hash check, atomic rename to <mods>/<id>-<version>.zip, then the zips of the same id
// with a **lower** version are deleted (each read again first; newer or equal ones stay and are listed in `kept`).
// The candidates come from `installed` (the catalog the caller already has); nullptr = scan the mods folder.
// Folder packages are never touched. `options.cancel` stops the work between the steps. Never throws.
[[nodiscard]] InstallResult install_from_index(const VerifiedIndex& index, const IndexMod& mod,
                                               const IndexVersion& version, Fetcher& fetcher,
                                               const std::filesystem::path& mods_dir, const PackageOptions& options,
                                               const Catalog* installed = nullptr);

}  // namespace oa4::mods
