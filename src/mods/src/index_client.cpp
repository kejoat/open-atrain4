#include "oa4/mods/index_client.hpp"

#include <algorithm>
#include <array>
#include <compare>
#include <format>
#include <fstream>
#include <map>
#include <system_error>
#include <utility>

#include "oa4/content/json.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/mods/json_value.hpp"

namespace oa4::mods {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kIndexFile = "index.json";
constexpr std::string_view kSignatureFile = "index.json.minisig";
constexpr std::string_view kStateFile = "state.json";
constexpr std::size_t kChunk = 64 * 1024;
constexpr std::uint64_t kMaxStateBytes = 64 * 1024;

std::span<const std::uint8_t> as_bytes(const std::string& s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

std::optional<std::string> fetch_all(Fetcher& fetcher, std::string_view url, std::uint64_t max_bytes,
                                     std::string& out) {
    out.clear();
    return fetcher.fetch(url, max_bytes, [&](std::span<const std::uint8_t> chunk) {
        out.append(reinterpret_cast<const char*>(chunk.data()), chunk.size());
        return true;
    });
}

std::optional<std::string> read_small_file(const fs::path& path, std::uint64_t max_bytes, std::string& out) {
    FileFetcher f;
    return fetch_all(f, path_to_file_url(path), max_bytes, out);
}

bool write_file(const fs::path& path, std::string_view data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file.flush());
}

struct CacheState {
    std::string url;
    std::int64_t sequence = 0;
    std::int64_t checked = 0;
};

// state.json of the cache; nullopt when missing or unreadable (then there is no rollback state).
std::optional<CacheState> read_state(const fs::path& dir) {
    std::string text;
    if (read_small_file(dir / kStateFile, kMaxStateBytes, text)) {
        return std::nullopt;
    }
    const auto parsed = parse_json(text);
    if (!parsed.value || !parsed.value->is_object()) {
        return std::nullopt;
    }
    const JsonValue* url = parsed.value->find("url");
    const JsonValue* seq = parsed.value->find("sequence");
    const JsonValue* checked = parsed.value->find("checked");
    if (url == nullptr || !url->is_string() || seq == nullptr || !seq->is_integer() || checked == nullptr ||
        !checked->is_integer()) {
        return std::nullopt;
    }
    return CacheState{.url = url->string, .sequence = seq->as_integer(), .checked = checked->as_integer()};
}

std::string state_json(const CacheState& s) {
    content::JsonWriter w(true);
    w.begin_object().key("url").value(s.url).key("sequence").value(s.sequence).key("checked").value(s.checked);
    w.end_object();
    return w.str() + "\n";
}

// Rollback state per signing key (design 5.2): {"keys": {"<key id>": {"sequence": N, "sha256": "<hex>"}}}.
struct KeyState {
    std::int64_t sequence = 0;
    std::string sha256;  // of the index bytes of that sequence
};
using KeyStates = std::map<std::string, KeyState, std::less<>>;
constexpr std::size_t kMaxKeyStates = 64;

fs::path key_state_path(const IndexClientConfig& config) {
    return config.key_state_file.empty() ? config.cache_dir / "keys.json" : config.key_state_file;
}

// A missing file is "nothing seen yet"; a damaged one is treated the same, with a warning (only someone with access
// to the user folder can damage it, and they could delete it as well).
KeyStates read_key_states(const fs::path& path) {
    KeyStates out;
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return out;
    }
    std::string text;
    if (auto e = read_small_file(path, kMaxStateBytes, text)) {
        OA4_LOG_WARN("mods", "mod index: the rollback state {} cannot be read ({}); starting without it",
                     log::path_str(path), *e);
        return out;
    }
    const auto parsed = parse_json(text);
    const JsonValue* keys = parsed.value && parsed.value->is_object() ? parsed.value->find("keys") : nullptr;
    if (keys == nullptr || !keys->is_object()) {
        OA4_LOG_WARN("mods", "mod index: the rollback state {} is damaged; starting without it", log::path_str(path));
        return out;
    }
    for (const JsonMember& m : keys->members) {
        const JsonValue* seq = m.value.is_object() ? m.value.find("sequence") : nullptr;
        const JsonValue* sha = m.value.is_object() ? m.value.find("sha256") : nullptr;
        if (seq != nullptr && seq->is_integer() && sha != nullptr && sha->is_string()) {
            out[m.key] = KeyState{.sequence = seq->as_integer(), .sha256 = sha->string};
        }
    }
    return out;
}

bool write_key_states(const fs::path& path, const KeyStates& states) {
    content::JsonWriter w(true);
    w.begin_object().key("keys").begin_object();
    for (const auto& [id, s] : states) {
        w.key(id).begin_object().key("sequence").value(s.sequence).key("sha256").value(s.sha256).end_object();
    }
    w.end_object().end_object();
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const fs::path tmp = path.string() + ".tmp";
    if (!write_file(tmp, w.str() + "\n")) {
        return false;
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

// The rollback rule against the highest index seen from `signer`; the reason when `index` must be refused.
std::optional<std::string> check_key_state(const KeyStates& states, const MinisignKeyId& signer, const ModIndex& index,
                                           std::string_view digest) {
    const auto it = states.find(key_id_text(signer));
    if (it == states.end()) {
        return std::nullopt;
    }
    if (index.sequence < it->second.sequence) {
        return std::format("sequence {} is older than an index already seen from key {} (sequence {})", index.sequence,
                           key_id_text(signer), it->second.sequence);
    }
    if (index.sequence == it->second.sequence && digest != it->second.sha256) {
        return std::format("same sequence {} as an index already seen from key {}, but different content",
                           index.sequence, key_id_text(signer));
    }
    return std::nullopt;
}

IndexResult fail(std::string error) {
    OA4_LOG_WARN("mods", "mod index: {}", error);
    return IndexResult{.index = std::nullopt, .error = std::move(error)};
}

// Removes the download file on every way out of install_from_index.
class RemoveOnExit {
public:
    explicit RemoveOnExit(fs::path path) : path_(std::move(path)) {}
    RemoveOnExit(const RemoveOnExit&) = delete;
    RemoveOnExit& operator=(const RemoveOnExit&) = delete;
    RemoveOnExit(RemoveOnExit&&) = delete;
    RemoveOnExit& operator=(RemoveOnExit&&) = delete;
    ~RemoveOnExit() {
        std::error_code ec;
        fs::remove(path_, ec);
    }

private:
    fs::path path_;
};

}  // namespace

std::optional<std::string> FileFetcher::fetch(std::string_view url, std::uint64_t max_bytes, const Sink& sink) {
    std::string error;
    const auto path = file_url_to_path(url, error);
    if (!path) {
        return error;
    }
    std::error_code ec;
    if (!fs::is_regular_file(*path, ec)) {
        return std::format("{} is not a file", log::path_str(*path));
    }
    std::ifstream file(*path, std::ios::binary);
    if (!file) {
        return std::format("cannot open {}", log::path_str(*path));
    }
    std::vector<std::uint8_t> buffer(kChunk);
    std::uint64_t total = 0;
    while (file) {
        if (cancel_ != nullptr && cancel_->load()) {
            return "transfer cancelled";
        }
        file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        const auto n = static_cast<std::size_t>(file.gcount());
        if (n == 0) {
            break;
        }
        total += n;
        if (total > max_bytes) {
            return std::format("{} is larger than {} bytes", log::path_str(*path), max_bytes);
        }
        if (!sink(std::span<const std::uint8_t>(buffer.data(), n))) {
            return "transfer aborted";
        }
    }
    if (file.bad()) {
        return std::format("read error in {}", log::path_str(*path));
    }
    return std::nullopt;
}

std::optional<std::string> verify_index(std::span<const std::uint8_t> index_bytes, std::string_view signature_text,
                                        std::span<const MinisignPublicKey> keys, const SignatureBackend* backend,
                                        std::string_view file_name, std::string_view index_url, std::int64_t now,
                                        ModIndex& out, MinisignKeyId* signer) {
    std::string error;
    const auto sig = parse_minisign_signature(signature_text, error);
    if (!sig) {
        return "bad signature file: " + error;
    }
    if (auto bad = verify_minisign(index_bytes, *sig, keys, backend, file_name)) {
        return *bad;
    }
    // Optional binding (design 4.1): a publisher who signs with -t "... url:<address>" makes the index valid only at
    // that address, so a copy of it served elsewhere (another channel of the same key) is refused.
    if (const auto bound = trusted_comment_field(sig->trusted_comment, "url");
        bound && !index_url.empty() && *bound != index_url) {
        return std::format("the signature binds the index to {}, not to this address",
                           log::untrusted(*bound, kMaxIndexUrlChars));
    }
    if (signer != nullptr) {
        *signer = sig->key_id;
    }
    const std::string_view text(reinterpret_cast<const char*>(index_bytes.data()), index_bytes.size());
    auto parsed = parse_mod_index(text);
    if (!parsed.ok()) {
        // Signed but invalid: the publisher's mistake; name the first problems.
        std::string list;
        for (std::size_t i = 0; i < parsed.errors.size() && i < 5; ++i) {
            list += (i == 0 ? "" : "; ") + parsed.errors[i];
        }
        return std::format("the index is signed but invalid ({} problem(s)): {}", parsed.errors.size(), list);
    }
    if (parsed.index->expires <= now) {
        return std::format("the index expired at {} (Unix time); the publisher has to sign a new one",
                           parsed.index->expires);
    }
    out = std::move(*parsed.index);
    return std::nullopt;
}

IndexResult refresh_index(const IndexClientConfig& config) {
    if (config.fetcher == nullptr) {
        return fail("no fetcher configured");
    }
    if (!config.url.starts_with("https://") && !config.url.starts_with("file://")) {
        return fail(std::format("index URL '{}' must start with https:// or file://", log::untrusted(config.url, 256)));
    }
    OA4_LOG_INFO("mods", "mod index: checking {}", log::untrusted(config.url, 512));
    std::string index_text;
    if (auto e = fetch_all(*config.fetcher, config.url, kMaxIndexBytes, index_text)) {
        return fail(std::format("cannot fetch {}: {}", log::untrusted(config.url, 512), *e));
    }
    std::string sig_text;
    const std::string sig_url = config.url + ".minisig";
    if (auto e = fetch_all(*config.fetcher, sig_url, kMaxSignatureFileBytes, sig_text)) {
        return fail(std::format("cannot fetch the signature {}: {}", log::untrusted(sig_url, 512), *e));
    }
    ModIndex index;
    MinisignKeyId signer{};
    if (auto e = verify_index(as_bytes(index_text), sig_text, config.keys, config.backend, url_file_name(config.url),
                              config.url, config.now, index, &signer)) {
        return fail(std::format("{} refused: {}", log::untrusted(config.url, 512), *e));
    }
    // Rollback rules (design 5.2). Per signing key first: that state survives a new URL and a cleared cache.
    const std::string digest = sha256_hex(std::string_view(index_text));
    const fs::path key_file = key_state_path(config);
    KeyStates states = read_key_states(key_file);
    if (auto e = check_key_state(states, signer, index, digest)) {
        return fail(std::format("{} refused: {}", log::untrusted(config.url, 512), *e));
    }
    // Then against the cached index of the same URL (it may predate the key state).
    if (const auto state = read_state(config.cache_dir); state && state->url == config.url) {
        if (index.sequence < state->sequence) {
            return fail(std::format("{} refused: sequence {} is older than the index already seen (sequence {})",
                                    log::untrusted(config.url, 512), index.sequence, state->sequence));
        }
        if (index.sequence == state->sequence) {
            std::string cached;
            if (auto e = read_small_file(config.cache_dir / kIndexFile, kMaxIndexBytes, cached)) {
                // No usable cached copy to compare with: the same as no cache (the key state above still holds).
                OA4_LOG_INFO("mods",
                             "mod index: the cached index of sequence {} cannot be read ({}); treated as no "
                             "cache",
                             state->sequence, *e);
            } else if (cached != index_text) {
                return fail(std::format("{} refused: same sequence {} as the cached index but different content",
                                        log::untrusted(config.url, 512), index.sequence));
            }
        }
    }
    const std::string signer_text = key_id_text(signer);
    if (const auto it = states.find(signer_text); it == states.end() || it->second.sequence < index.sequence) {
        states[signer_text] = KeyState{.sequence = index.sequence, .sha256 = digest};
        if (states.size() > kMaxKeyStates) {  // keys the player no longer uses go first
            std::erase_if(states, [&](const auto& entry) {
                return std::ranges::none_of(
                    config.keys, [&](const MinisignPublicKey& k) { return key_id_text(k.key_id) == entry.first; });
            });
        }
        if (!write_key_states(key_file, states)) {
            OA4_LOG_WARN("mods", "mod index: cannot write the rollback state {}", log::path_str(key_file));
        }
    }
    std::error_code ec;
    fs::create_directories(config.cache_dir, ec);
    const CacheState state{.url = config.url, .sequence = index.sequence, .checked = config.now};
    const std::array<std::pair<std::string_view, std::string>, 3> files{
        {{kIndexFile, index_text}, {kSignatureFile, sig_text}, {kStateFile, state_json(state)}}};
    for (const auto& [name, data] : files) {
        const fs::path tmp = config.cache_dir / (std::string{name} + ".tmp");
        if (!write_file(tmp, data)) {
            OA4_LOG_WARN("mods", "mod index: cannot write the cache file {}; the index is used without cache",
                         log::path_str(tmp));
            break;
        }
        fs::rename(tmp, config.cache_dir / name, ec);
        if (ec) {
            OA4_LOG_WARN("mods", "mod index: cannot update the cache {}: {}", log::path_str(config.cache_dir / name),
                         ec.message());
            break;
        }
    }
    OA4_LOG_INFO("mods", "mod index: '{}' sequence {} verified, {} mod(s)", log::untrusted(index.name, 128),
                 index.sequence, index.mods.size());
    return IndexResult{
        .index =
            VerifiedIndex{.index = std::move(index), .url = config.url, .checked = config.now, .from_cache = false},
        .error = {}};
}

IndexResult load_cached_index(const IndexClientConfig& config) {
    const auto state = read_state(config.cache_dir);
    if (!state || state->url != config.url) {
        return IndexResult{.index = std::nullopt, .error = "no cached index for this URL"};
    }
    std::string index_text;
    std::string sig_text;
    if (auto e = read_small_file(config.cache_dir / kIndexFile, kMaxIndexBytes, index_text)) {
        return fail("cached index unreadable: " + *e);
    }
    if (auto e = read_small_file(config.cache_dir / kSignatureFile, kMaxSignatureFileBytes, sig_text)) {
        return fail("cached signature unreadable: " + *e);
    }
    ModIndex index;
    MinisignKeyId signer{};
    if (auto e = verify_index(as_bytes(index_text), sig_text, config.keys, config.backend, url_file_name(config.url),
                              config.url, config.now, index, &signer)) {
        return fail("cached index refused: " + *e);
    }
    if (index.sequence != state->sequence) {
        return fail("cached index refused: its sequence does not match the cache state");
    }
    // A cache replaced by an older signed pair (with a matching state.json) is a rollback too.
    if (auto e = check_key_state(read_key_states(key_state_path(config)), signer, index,
                                 sha256_hex(std::string_view(index_text)))) {
        return fail("cached index refused: " + *e);
    }
    return IndexResult{
        .index =
            VerifiedIndex{.index = std::move(index), .url = config.url, .checked = state->checked, .from_cache = true},
        .error = {}};
}

std::string_view to_string(OfferState state) noexcept {
    switch (state) {
        case OfferState::available:
            return "new";
        case OfferState::update:
            return "update";
        case OfferState::installed:
            return "installed";
        case OfferState::folder:
            return "folder";
        case OfferState::incompatible:
            return "incompatible";
    }
    return "?";
}

std::vector<Offer> list_offers(const ModIndex& index, const Catalog& installed, const Semver& game_version) {
    std::vector<Offer> out;
    out.reserve(index.mods.size());
    for (const IndexMod& mod : index.mods) {
        Offer offer{.mod = &mod, .version = newest_compatible(mod, game_version), .state = OfferState::available};
        const CatalogEntry* used = nullptr;
        for (const CatalogEntry& e : installed.entries) {
            if (e.status == PackageStatus::ok && e.package.manifest && e.package.manifest->id == mod.id) {
                used = &e;
            }
        }
        if (used != nullptr) {
            const Semver& have = used->package.manifest->version;
            offer.installed_version = have.to_string();
            if (used->package.kind == PackageKind::folder) {
                offer.state = OfferState::folder;
            } else if (offer.version != nullptr &&
                       compare_versions(have, offer.version->version) == std::strong_ordering::less) {
                offer.state = OfferState::update;
            } else {
                offer.state = OfferState::installed;
            }
        } else if (offer.version == nullptr) {
            offer.state = OfferState::incompatible;
        }
        out.push_back(std::move(offer));
    }
    return out;
}

InstallResult install_from_index(const VerifiedIndex& index, const IndexMod& mod, const IndexVersion& version,
                                 Fetcher& fetcher, const fs::path& mods_dir, const PackageOptions& options,
                                 const Catalog* installed) {
    InstallResult r;
    const std::string label = std::format("'{}' {}", mod.id, version.version.to_string());
    const auto failed = [&](std::string why) {
        OA4_LOG_WARN("mods", "mod index: install of {} failed: {}", label, why);
        r.error = std::move(why);
        return r;
    };
    std::string error;
    const auto url = resolve_package_url(index.url, version.url, error);
    if (!url) {
        return failed(std::format("package URL '{}': {}", log::untrusted(version.url, 256), error));
    }
    OA4_LOG_INFO("mods", "mod index: installing {} from {} ({} bytes, sha256 {})", label, log::untrusted(*url, 512),
                 version.size, version.sha256);
    const std::string name = std::format("{}-{}.zip", mod.id, version.version.to_string());
    const fs::path download_dir = mods_dir / ".download";
    std::error_code ec;
    fs::create_directories(download_dir, ec);
    if (ec) {
        return failed(std::format("cannot create {}: {}", log::path_str(download_dir), ec.message()));
    }
    const fs::path part = download_dir / name;
    const RemoveOnExit cleanup(part);
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) {
            return failed(std::format("cannot write {}", log::path_str(part)));
        }
        Sha256 hash;
        std::uint64_t total = 0;
        const auto e = fetcher.fetch(*url, version.size, [&](std::span<const std::uint8_t> chunk) {
            out.write(reinterpret_cast<const char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
            hash.update(chunk);
            total += chunk.size();
            return out.good();
        });
        if (e) {
            return failed("download: " + *e);
        }
        if (!out.flush()) {
            return failed(std::format("cannot write {}", log::path_str(part)));
        }
        if (total != version.size) {
            return failed(std::format("download has {} bytes, the index says {}", total, version.size));
        }
        if (const std::string got = to_hex(hash.finish()); got != version.sha256) {
            return failed(std::format("SHA-256 {} does not match the index ({})", got, version.sha256));
        }
    }
    if (options.cancel != nullptr && options.cancel->load()) {
        return failed("cancelled");
    }
    const Package package = read_package(part, options);
    if (!package.ok()) {
        std::string list;
        for (std::size_t i = 0; i < package.errors.size() && i < 5; ++i) {
            list += (i == 0 ? "" : "; ") + package.errors[i].to_string();
        }
        return failed(std::format("the package is rejected ({} error(s)): {}", package.errors.size(), list));
    }
    const ModManifest& m = *package.manifest;
    if (m.id != mod.id || !(m.version == version.version)) {
        return failed(std::format("the package is mod '{}' {}, not what the index lists", m.id, m.version.to_string()));
    }
    if (!version.package_hash.empty() && package.hash != version.package_hash) {
        return failed(std::format("package hash {} does not match the index ({})", package.hash, version.package_hash));
    }
    const fs::path target = mods_dir / name;
    if (fs::exists(target, ec)) {
        const Package existing = read_package(target, options);
        if (!existing.ok() || existing.hash != package.hash) {
            return failed(std::format("{} already exists and is a different file; remove or rename it first",
                                      log::path_str(target)));
        }
        OA4_LOG_INFO("mods", "mod index: {} is already installed as {}", label, log::path_str(target));
    } else {
        fs::rename(part, target, ec);
        if (ec) {
            return failed(std::format("cannot move the package to {}: {}", log::path_str(target), ec.message()));
        }
    }
    r.installed = target;
    r.package = package;
    r.package.location = target;
    // Older zips of the same id would compete by file name (packages.md "Several copies"): they go. Newer or equal
    // versions under another name stay (the player put them there); folders always stay. The candidates come from
    // the catalog the caller has (no new scan of the whole folder); each is read again before it is deleted.
    Catalog scanned;
    if (installed == nullptr) {
        scanned = scan_mods_dir(mods_dir, options);
        installed = &scanned;
    }
    for (const CatalogEntry& e : installed->entries) {
        const Package& p = e.package;
        if (!p.manifest || p.manifest->id != mod.id || fs::equivalent(p.location, target, ec)) {
            continue;
        }
        if (p.kind == PackageKind::folder) {
            OA4_LOG_WARN("mods", "mod index: the folder {} has the same id and still wins over the zip",
                         log::path_str(p.location));
            continue;
        }
        if (options.cancel != nullptr && options.cancel->load()) {
            OA4_LOG_INFO("mods", "mod index: cancelled before {} was checked; it stays", log::path_str(p.location));
            r.kept.push_back(p.location);
            continue;
        }
        if (!fs::exists(p.location, ec)) {
            continue;  // gone since the scan
        }
        const Package current = read_package(p.location, options);  // it may have changed since the scan
        if (!current.manifest || current.manifest->id != mod.id ||
            compare_versions(current.manifest->version, version.version) != std::strong_ordering::less) {
            OA4_LOG_INFO("mods", "mod index: {} ({}) is not an older version of {}; it stays",
                         log::path_str(p.location),
                         current.manifest ? current.manifest->version.to_string() : std::string{"unreadable"}, label);
            r.kept.push_back(p.location);
            continue;
        }
        if (fs::remove(p.location, ec)) {
            OA4_LOG_INFO("mods", "mod index: removed the older package {} ({})", log::path_str(p.location),
                         current.manifest->version.to_string());
            r.removed.push_back(p.location);
        } else {
            OA4_LOG_WARN("mods", "mod index: cannot remove the older package {}: {}", log::path_str(p.location),
                         ec.message());
            r.kept.push_back(p.location);
        }
    }
    OA4_LOG_INFO("mods", "mod index: installed {} as {} (package hash {})", label, log::path_str(target), package.hash);
    return r;
}

std::vector<fs::path> older_zips(const Catalog& installed, std::string_view id, const Semver& version) {
    std::vector<fs::path> out;
    for (const CatalogEntry& e : installed.entries) {
        const Package& p = e.package;
        if (p.kind == PackageKind::zip && p.manifest && p.manifest->id == id &&
            compare_versions(p.manifest->version, version) == std::strong_ordering::less) {
            out.push_back(p.location);
        }
    }
    return out;
}

}  // namespace oa4::mods
