#include "oa4/mods/package.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"

namespace oa4::mods {
namespace fs = std::filesystem;

namespace {

constexpr std::string_view kManifestName = "mod.json";
constexpr std::size_t kChunk = 64 * 1024;
constexpr std::uint64_t kMaxZeroCheck = 64 * 1024;  // OriginalFiles::add: largest file checked for zero content

std::string u8_to_string(const std::u8string& s) {
    return {s.begin(), s.end()};
}

std::string file_name(const fs::path& path) {
    return u8_to_string(path.filename().generic_u8string());
}

bool has_zip_extension(const fs::path& path) {
    std::string ext = u8_to_string(path.extension().generic_u8string());
    std::ranges::transform(ext, ext.begin(),
                           [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; });
    return ext == ".zip";
}

std::string to_lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; });
    return s;
}

// Hash, size and (for mod.json) text of one file, read in chunks with a size cap.
struct ReadResult {
    std::uint64_t size = 0;
    std::string sha256;
    std::string text;  // only when requested
    std::optional<std::string> error;
};

ReadResult hash_file(const fs::path& path, std::uint64_t max_size, bool keep_text) {
    ReadResult r;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        r.error = "cannot open the file";
        return r;
    }
    Sha256 sha;
    std::array<char, kChunk> buffer{};
    while (in) {
        in.read(buffer.data(), buffer.size());
        const auto n = static_cast<std::size_t>(in.gcount());
        if (n == 0) {
            break;
        }
        r.size += n;
        if (r.size > max_size) {
            r.error = std::format("larger than the per-file limit of {} bytes", max_size);
            return r;
        }
        const std::string_view chunk(buffer.data(), n);
        sha.update(chunk);
        if (keep_text) {
            r.text.append(chunk);
        }
    }
    if (in.bad()) {
        r.error = "read error";
        return r;
    }
    r.sha256 = to_hex(sha.finish());
    return r;
}

void add_error(Package& p, std::string file, std::string message) {
    p.errors.push_back({.file = std::move(file), .message = std::move(message)});
}

// Parses mod.json (if found) so that even a rejected package is named with id and version (D5).
void apply_manifest(Package& p, const std::optional<std::string>& manifest_text) {
    if (manifest_text) {
        auto result = parse_manifest(*manifest_text);
        for (const auto& e : result.errors) {
            add_error(p, std::string(kManifestName), e.to_string());
        }
        p.manifest = std::move(result.manifest);
        return;
    }
    std::string hint;
    for (const auto& f : p.files) {
        const std::string lower = to_lower(f.path);
        if (lower == kManifestName || lower.ends_with("/mod.json")) {
            hint = std::format(
                " (found '{}': mod.json must be at the top level of the package, spelled in lower "
                "case; zip the folder's contents, not the folder)",
                f.path);
            break;
        }
    }
    add_error(p, {}, std::format("no mod.json at the package root{}", hint));
}

// Common last step for folders and zips whose files were all read: original-file guard, manifest, hash.
void finish(Package& p, const std::optional<std::string>& manifest_text, const PackageOptions& options) {
    std::ranges::sort(p.files, {}, &PackageFile::path);
    if (options.originals != nullptr) {
        for (const auto& f : p.files) {
            if (const auto* m = (f.size > 0) ? options.originals->find(f.size, f.sha256) : nullptr) {
                add_error(p, f.path,
                          std::format("is a copy of the original game file {} (edition {}, {} bytes, SHA-256 {}); "
                                      "mods must not contain original game data, the game reads it from the "
                                      "player's own installation",
                                      m->path, m->edition, f.size, f.sha256));
            }
        }
    }
    apply_manifest(p, manifest_text);
    p.hash = package_hash(p.files);
}

void read_zip(Package& p, const ZipArchive& archive, const PackageOptions& options) {
    if (!archive.is_open()) {
        return;
    }
    // A zip that broke a rule is not unpacked further (its total size may be huge); only mod.json is read, to name
    // the mod in the messages.
    const bool rejected = !p.errors.empty();
    std::optional<std::string> manifest_text;
    for (const ZipEntry& entry : archive.entries()) {
        if (options.cancel != nullptr && options.cancel->load()) {
            add_error(p, {}, "reading was cancelled");
            return;
        }
        const bool is_manifest = entry.name == kManifestName;
        if (rejected && !is_manifest) {
            continue;
        }
        if (is_manifest && entry.size > kMaxManifestBytes) {
            add_error(p, entry.name, std::format("{} bytes, more than the limit of {}", entry.size, kMaxManifestBytes));
            continue;
        }
        Sha256 sha;
        std::string text;
        const auto error = archive.read(entry, [&](std::span<const std::uint8_t> chunk) {
            sha.update(chunk);
            if (is_manifest) {
                text.append(reinterpret_cast<const char*>(chunk.data()), chunk.size());
            }
        });
        if (error) {
            add_error(p, entry.name, *error);
            continue;
        }
        p.files.push_back({.path = entry.name, .size = entry.size, .sha256 = to_hex(sha.finish())});
        if (is_manifest) {
            manifest_text = std::move(text);
        }
    }
    if (rejected) {
        if (manifest_text) {
            apply_manifest(p, manifest_text);
        }
        return;
    }
    finish(p, manifest_text, options);
}

// Reads only <folder>/mod.json, to name a rejected folder package in the messages.
void identify_folder(Package& p) {
    if (p.manifest) {
        return;
    }
    const fs::path file = p.location / kManifestName;
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(file, ec))) {
        return;
    }
    auto r = hash_file(file, kMaxManifestBytes, true);
    if (!r.error) {
        apply_manifest(p, r.text);
    }
}

void read_folder_files(Package& p, const PackageOptions& options);

void read_folder(Package& p, const PackageOptions& options) {
    read_folder_files(p, options);
    if (!p.errors.empty()) {
        identify_folder(p);
    }
}

void read_folder_files(Package& p, const PackageOptions& options) {
    const auto& limits = options.limits;
    std::error_code ec;
    fs::recursive_directory_iterator it(p.location, fs::directory_options::none, ec);
    if (ec) {
        add_error(p, {}, std::format("cannot list the folder: {}", ec.message()));
        return;
    }
    std::vector<std::string> paths;
    std::optional<std::string> manifest_text;
    std::size_t count = 0;
    std::uint64_t total = 0;
    for (const fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
        if (ec) {
            add_error(p, {}, std::format("cannot list the folder: {}", ec.message()));
            return;
        }
        if (++count > limits.max_entries) {
            add_error(p, {}, std::format("more than {} files and folders", limits.max_entries));
            return;
        }
        const fs::directory_entry& entry = *it;
        const std::string rel = u8_to_string(entry.path().lexically_relative(p.location).generic_u8string());
        if (auto why = check_package_path(rel)) {
            add_error(p, printable_path(rel), *why);
            it.disable_recursion_pending();
            continue;
        }
        const fs::file_status st = entry.symlink_status(ec);
        if (fs::is_symlink(st)) {
            add_error(p, rel, "symbolic link (not allowed in mod packages)");
            it.disable_recursion_pending();
            continue;
        }
        paths.push_back(rel);
        if (fs::is_directory(st)) {
            continue;
        }
        if (!fs::is_regular_file(st)) {
            add_error(p, rel, "not a regular file or folder (junction, device or other special file)");
            it.disable_recursion_pending();
            continue;
        }
        if (!is_allowed_file_type(rel)) {
            add_error(p, rel,
                      "file type not allowed (allowed: json lua png wav flac ogg txt md, LICENSE/README, and the "
                      "original map file names inside maps/)");
            continue;
        }
        const bool is_manifest = rel == kManifestName;
        const std::uint64_t cap = is_manifest ? kMaxManifestBytes : limits.max_file_size;
        auto r = hash_file(entry.path(), cap, is_manifest);
        if (r.error) {
            add_error(p, rel, *r.error);
            continue;
        }
        total += r.size;
        if (total > limits.max_total_size) {
            add_error(p, {}, std::format("total size exceeds the limit of {} bytes", limits.max_total_size));
            return;
        }
        p.files.push_back({.path = rel, .size = r.size, .sha256 = std::move(r.sha256)});
        if (is_manifest) {
            manifest_text = std::move(r.text);
        }
    }
    // Linux allows names that differ only in case; Windows does not, so the package would differ between them.
    check_case_collisions(paths, p.errors);
    if (p.errors.empty()) {
        finish(p, manifest_text, options);
    }
}

}  // namespace

OriginalFiles OriginalFiles::from(const content::EditionDb& db) {
    OriginalFiles originals;
    for (const auto& edition : db.editions()) {
        for (const auto& file : edition.files) {
            originals.add(file.size, file.sha256, {.edition = edition.id, .path = file.path});
        }
    }
    return originals;
}

void OriginalFiles::add(std::uint64_t size, std::string sha256, Match where) {
    if (size == 0) {
        return;  // empty files carry no content
    }
    // Files of zero bytes only carry no content either: an original map without office towers has an all-zero
    // MA.DAT, and an own map without towers must not be rejected for having the same empty buffer (M9.11). Only
    // small files are checked (map buffers are at most 32 KiB); the zero hash is computed once per size.
    if (size <= kMaxZeroCheck) {
        static std::mutex mutex;
        static std::unordered_map<std::uint64_t, std::string> zero_hashes;
        const std::scoped_lock lock(mutex);
        auto [it, inserted] = zero_hashes.try_emplace(size);
        if (inserted) {
            it->second = sha256_hex(std::vector<std::uint8_t>(static_cast<std::size_t>(size), 0));
        }
        if (it->second == sha256) {
            return;
        }
    }
    auto& list = by_size_[size];
    if (std::ranges::any_of(list, [&](const Known& k) { return k.sha256 == sha256; })) {
        return;  // same file in several editions: the first (preferred) edition names it
    }
    list.push_back({.sha256 = std::move(sha256), .where = std::move(where)});
    ++count_;
}

const OriginalFiles::Match* OriginalFiles::find(std::uint64_t size, std::string_view sha256) const {
    const auto it = by_size_.find(size);
    if (it == by_size_.end()) {
        return nullptr;
    }
    for (const auto& k : it->second) {
        if (k.sha256 == sha256) {
            return &k.where;
        }
    }
    return nullptr;
}

const PackageFile* Package::find(std::string_view path) const noexcept {
    const auto it = std::ranges::lower_bound(files, path, std::less<>{}, &PackageFile::path);
    return it != files.end() && it->path == path ? &*it : nullptr;
}

std::string Package::label() const {
    if (manifest) {
        return std::format("'{}' {} ({})", manifest->id, manifest->version.to_string(), printable_location(location));
    }
    return std::format("({})", printable_location(location));
}

std::string_view to_string(PackageStatus status) noexcept {
    switch (status) {
        case PackageStatus::ok:
            return "ok";
        case PackageStatus::rejected:
            return "rejected";
        case PackageStatus::shadowed:
            return "shadowed";
    }
    return "?";
}

std::string package_hash(std::span<const PackageFile> files) {
    Sha256 sha;
    for (const auto& f : files) {
        sha.update(f.path);
        sha.update(std::string_view("\0", 1));
        sha.update(f.sha256);
        sha.update(std::string_view("\n"));
    }
    return to_hex(sha.finish());
}

Package read_package(const fs::path& path, const PackageOptions& options) {
    OA4_LOG_SCOPE("read_package", "path={}", log::path_str(path));
    Package p;
    p.location = path;
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
        p.kind = PackageKind::folder;
        read_folder(p, options);
    } else if (has_zip_extension(path) && fs::is_regular_file(path, ec)) {
        p.kind = PackageKind::zip;
        const ZipArchive archive = ZipArchive::open_file(path, options.limits, p.errors);
        read_zip(p, archive, options);
    } else {
        add_error(p, {}, "not a folder or .zip file");
    }
    return p;
}

Package read_zip_package(std::span<const std::uint8_t> data, const fs::path& label, const PackageOptions& options) {
    Package p;
    p.location = label;
    p.kind = PackageKind::zip;
    const ZipArchive archive = ZipArchive::open_memory(data, options.limits, p.errors);
    read_zip(p, archive, options);
    return p;
}

std::optional<std::string> read_package_file(const Package& package, std::string_view path,
                                             std::vector<std::uint8_t>& out, const PackageLimits& limits) {
    OA4_LOG_SCOPE("read_package_file", "package={} file={}", log::path_str(package.location), path);
    out.clear();
    const PackageFile* recorded = package.find(path);
    if (recorded == nullptr) {
        return std::format("{} is not in the package", path);
    }
    if (package.kind == PackageKind::zip) {
        std::vector<PackageError> errors;
        const ZipArchive archive = ZipArchive::open_file(package.location, limits, errors);
        if (!archive.is_open() || !errors.empty()) {
            return errors.empty() ? std::string("cannot open the zip file") : errors.front().to_string();
        }
        const ZipEntry* entry = archive.find(path);
        if (entry == nullptr) {
            return std::format("{} is no longer in the zip file", path);
        }
        if (auto error = archive.read_all(*entry, out)) {
            return std::format("{}: {}", path, *error);
        }
    } else {
        const fs::path file = package.location / fs::path(std::u8string(path.begin(), path.end()));
        std::error_code ec;
        if (fs::is_symlink(fs::symlink_status(file, ec))) {
            return std::format("{} is now a symbolic link", path);
        }
        auto r = hash_file(file, limits.max_file_size, true);
        if (r.error) {
            return std::format("{}: {}", path, *r.error);
        }
        out.assign(r.text.begin(), r.text.end());
    }
    if (sha256_hex(out) != recorded->sha256) {
        out.clear();
        return std::format("{} changed since the package was scanned (hash differs)", path);
    }
    return std::nullopt;
}

std::vector<const Package*> Catalog::available() const {
    std::vector<const Package*> result;
    for (const auto& e : entries) {
        if (e.status == PackageStatus::ok) {
            result.push_back(&e.package);
        }
    }
    std::ranges::sort(result, {}, [](const Package* p) { return p->manifest->id; });
    return result;
}

namespace {

void resolve_duplicates(Catalog& catalog) {
    // Same id more than once: a folder wins over zips, otherwise the first by file name.
    std::map<std::string, std::vector<CatalogEntry*>, std::less<>> by_id;
    for (auto& e : catalog.entries) {
        if (e.status == PackageStatus::ok) {
            by_id[e.package.manifest->id].push_back(&e);
        }
    }
    for (auto& [id, list] : by_id) {
        if (list.size() < 2) {
            continue;
        }
        const auto folder =
            std::ranges::find_if(list, [](const CatalogEntry* e) { return e->package.kind == PackageKind::folder; });
        const CatalogEntry* winner = folder != list.end() ? *folder : list.front();
        for (CatalogEntry* e : list) {
            if (e == winner) {
                continue;
            }
            e->status = PackageStatus::shadowed;
            e->reason = std::format(
                "mod '{}' is also installed as {}, which is used instead ({})", id,
                log::path_str(winner->package.location),
                winner->package.kind == PackageKind::folder ? "a folder wins over a zip" : "first by file name");
            OA4_LOG_WARN("mods", "mod package {} not used: {}", e->package.label(), e->reason);
        }
    }
}

}  // namespace

Catalog scan_mods_dir(const fs::path& dir, const PackageOptions& options) {
    OA4_LOG_SCOPE("scan_mods_dir", "dir={}", log::path_str(dir));
    Catalog catalog;
    catalog.dir = dir;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        OA4_LOG_INFO("mods", "mods folder {} does not exist; no mods installed", log::path_str(dir));
        return catalog;
    }
    std::vector<fs::path> candidates;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& path = it->path();
        const std::string name = file_name(path);
        if (name.starts_with('.')) {
            continue;
        }
        if (it->is_directory(ec) || (has_zip_extension(path) && it->is_regular_file(ec))) {
            candidates.push_back(path);
        } else {
            OA4_LOG_DEBUG("mods", "{}: ignored (not a folder or .zip)", log::path_str(path));
        }
    }
    if (ec) {
        OA4_LOG_WARN("mods", "cannot list the mods folder {}: {}", log::path_str(dir), ec.message());
    }
    std::ranges::sort(candidates, {}, file_name);

    for (const auto& path : candidates) {
        CatalogEntry entry{.package = read_package(path, options), .status = PackageStatus::ok, .reason = {}};
        const Package& p = entry.package;
        if (!p.ok()) {
            entry.status = PackageStatus::rejected;
            entry.reason = p.errors.front().to_string();
            if (p.errors.size() > 1) {
                entry.reason += std::format(" (and {} more errors)", p.errors.size() - 1);
            }
            for (const auto& e : p.errors) {
                OA4_LOG_WARN("mods", "mod package {} rejected: {}", p.label(), e.to_string());
            }
        } else {
            OA4_LOG_DEBUG("mods", "mod package {}: {} files, hash {}", p.label(), p.files.size(), p.hash);
        }
        catalog.entries.push_back(std::move(entry));
    }
    resolve_duplicates(catalog);
    return catalog;
}

void update_catalog(Catalog& catalog, std::span<const fs::path> removed, Package added) {
    std::erase_if(catalog.entries, [&](const CatalogEntry& e) {
        return std::ranges::any_of(removed, [&](const fs::path& r) { return e.package.location == r; }) ||
               e.package.location == added.location;
    });
    for (CatalogEntry& e : catalog.entries) {
        if (e.status == PackageStatus::shadowed) {  // decided again below
            e.status = PackageStatus::ok;
            e.reason.clear();
        }
    }
    const std::string name = file_name(added.location);
    const auto at = std::ranges::find_if(catalog.entries,
                                         [&](const CatalogEntry& e) { return file_name(e.package.location) > name; });
    const PackageStatus status = added.ok() ? PackageStatus::ok : PackageStatus::rejected;
    std::string reason = added.ok() ? std::string{} : added.errors.front().to_string();
    catalog.entries.insert(at,
                           CatalogEntry{.package = std::move(added), .status = status, .reason = std::move(reason)});
    resolve_duplicates(catalog);
}

}  // namespace oa4::mods
