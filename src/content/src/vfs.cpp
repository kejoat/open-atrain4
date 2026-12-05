#include "oa4/content/vfs.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <system_error>
#include <utility>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"

namespace oa4::content {

namespace fs = std::filesystem;

namespace {

bool starts_with_folder(std::string_view key, std::string_view folder_key) {
    return key.size() > folder_key.size() && key.starts_with(folder_key) && key[folder_key.size()] == '/';
}

std::optional<std::string> read_file(const fs::path& file, std::vector<std::uint8_t>& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::format("cannot open {}", file.string());
    }
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec) {
        return std::format("cannot read the size of {}: {}", file.string(), ec.message());
    }
    out.resize(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!in && !out.empty()) {
        return std::format("cannot read {}", file.string());
    }
    return std::nullopt;
}

// Regular files below `root` as '/' paths relative to it; symbolic links and other special files are skipped.
std::vector<std::pair<std::string, fs::path>> walk(const fs::path& root) {
    std::vector<std::pair<std::string, fs::path>> out;
    std::error_code ec;
    auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        throw ContentError(std::format("cannot read the folder {}: {}", root.string(), ec.message()));
    }
    for (; it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            throw ContentError(std::format("cannot read below {}: {}", root.string(), ec.message()));
        }
        const fs::directory_entry& e = *it;
        if (e.is_symlink(ec)) {
            if (e.is_directory(ec)) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!e.is_regular_file(ec)) {
            continue;
        }
        out.emplace_back(fs::relative(e.path(), root, ec).generic_string(), e.path());
    }
    std::ranges::sort(out);
    return out;
}

void require_folder(const fs::path& root) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        throw ContentError(std::format("{} is not a folder", root.string()));
    }
}

bool is_map_folder_name(std::string_view upper) {
    return upper.size() == 5 && upper.starts_with("MAP") && std::isdigit(static_cast<unsigned char>(upper[3])) != 0 &&
           std::isdigit(static_cast<unsigned char>(upper[4])) != 0;
}

}  // namespace

std::uint8_t content_class_of(std::string_view path) noexcept {
    for (const std::string_view folder :
         {std::string_view{"MAPS"}, std::string_view{"RULES"}, std::string_view{"SCRIPTS"}}) {
        if (path.size() > folder.size() && path[folder.size()] == '/' &&
            std::ranges::equal(path.substr(0, folder.size()), folder,
                               [](char a, char b) { return std::toupper(static_cast<unsigned char>(a)) == b; })) {
            return kGameContent;
        }
    }
    return kCosmeticContent;
}

std::string vfs_key(std::string_view path) {
    std::string key(path);
    for (char& c : key) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return key;
}

// --- FolderLayer ---------------------------------------------------------------------------------------------------

FolderLayer::FolderLayer(std::string id, std::string label, const fs::path& root)
    : id_(std::move(id)), label_(std::move(label)), root_(root) {
    require_folder(root);
    for (auto& [rel, path] : walk(root)) {
        files_.push_back(std::move(rel));
    }
}

std::optional<std::string> FolderLayer::read(std::string_view path, std::vector<std::uint8_t>& out) const {
    if (!std::ranges::binary_search(files_, path)) {
        return std::format("{} has no file {}", label_, path);
    }
    return read_file(root_ / fs::path(std::string(path)), out);
}

// --- DataLayer -----------------------------------------------------------------------------------------------------

DataLayer::DataLayer(const fs::path& root, const EditionDb* db) : label_(std::format("game data ({})", root.string())) {
    OA4_LOG_SCOPE("DataLayer", "root={}", root.string());
    require_folder(root);
    std::vector<fs::path> bases;
    std::error_code ec;
    if (fs::is_directory(root / "editions", ec)) {
        std::vector<std::pair<int, std::string>> editions;
        for (const fs::directory_entry& e : fs::directory_iterator(root / "editions", ec)) {
            if (e.is_directory(ec) && fs::is_directory(e.path() / "files", ec)) {
                const std::string id = e.path().filename().string();
                const Edition* known = db != nullptr ? db->find(id) : nullptr;
                editions.emplace_back(known != nullptr ? known->priority : 1'000'000, id);
            }
        }
        std::ranges::sort(editions);
        for (const auto& [priority, id] : editions) {
            bases.push_back(root / "editions" / id / "files");
        }
    }
    if (bases.empty()) {
        bases.push_back(root);  // plain game folder
    }
    for (const fs::path& base : bases) {
        for (auto& [rel, path] : walk(base)) {
            const std::string name = vfs_key(path.filename().string());
            const std::string parent = vfs_key(path.parent_path().filename().string());
            std::string key = is_map_folder_name(parent) ? std::format("maps/{}/{}", parent, name) : name;
            if (!paths_.contains(key)) {
                paths_.emplace(std::move(key), path);
            }
        }
    }
    files_.reserve(paths_.size());
    for (const auto& [key, path] : paths_) {
        files_.push_back(key);
    }
    OA4_LOG_DEBUG("content", "base layer: {} files from {} folder(s) below {}", files_.size(), bases.size(),
                  root.string());
}

std::optional<fs::path> DataLayer::disk_path(std::string_view path) const {
    const auto it = paths_.find(path);
    if (it == paths_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::optional<std::string> DataLayer::read(std::string_view path, std::vector<std::uint8_t>& out) const {
    const auto file = disk_path(path);
    if (!file) {
        return std::format("{} has no file {}", label_, path);
    }
    return read_file(*file, out);
}

// --- Vfs -----------------------------------------------------------------------------------------------------------

void Vfs::mount(std::shared_ptr<const Layer> layer, std::uint8_t classes) {
    if (layer == nullptr) {
        throw ContentError("Vfs::mount: no layer");
    }
    Mounted m{.layer = std::move(layer), .classes = classes, .by_key = {}};
    for (const std::string& path : m.layer->files()) {
        m.by_key.emplace(vfs_key(path), path);
    }
    OA4_LOG_INFO("content", "VFS layer {}: {} ({} files, {}{})", layers_.size(), m.layer->label(), m.by_key.size(),
                 (classes & kCosmeticContent) != 0 ? "cosmetic" : "",
                 (classes & kGameContent) != 0 ? ((classes & kCosmeticContent) != 0 ? " + game" : "game") : "");
    layers_.push_back(std::move(m));
}

std::vector<VfsFile> Vfs::find_all(std::string_view path) const {
    std::vector<VfsFile> out;
    const std::string key = vfs_key(path);
    const std::uint8_t cls = content_class_of(key);
    for (std::size_t i = layers_.size(); i-- > 0;) {
        const Mounted& m = layers_[i];
        if ((m.classes & cls) == 0) {
            continue;
        }
        if (const auto it = m.by_key.find(key); it != m.by_key.end()) {
            out.push_back({.layer = m.layer.get(), .layer_index = i, .path = it->second});
        }
    }
    return out;
}

std::optional<VfsFile> Vfs::find(std::string_view path) const {
    std::vector<VfsFile> all = find_all(path);
    if (all.empty()) {
        return std::nullopt;
    }
    return std::move(all.front());
}

std::vector<VfsFile> Vfs::list(std::string_view folder) const {
    std::string prefix = vfs_key(folder);
    while (!prefix.empty() && prefix.back() == '/') {
        prefix.pop_back();
    }
    std::map<std::string, VfsFile, std::less<>> seen;
    for (std::size_t i = layers_.size(); i-- > 0;) {
        const Mounted& m = layers_[i];
        for (const auto& [key, path] : m.by_key) {
            if ((m.classes & content_class_of(key)) == 0 || (!prefix.empty() && !starts_with_folder(key, prefix))) {
                continue;
            }
            seen.try_emplace(key, VfsFile{.layer = m.layer.get(), .layer_index = i, .path = path});
        }
    }
    std::vector<VfsFile> out;
    out.reserve(seen.size());
    for (auto& [key, file] : seen) {
        out.push_back(std::move(file));
    }
    return out;
}

std::optional<std::string> Vfs::read(const VfsFile& file, std::vector<std::uint8_t>& out) const {
    if (file.layer == nullptr) {
        return std::string{"no layer"};
    }
    return file.layer->read(file.path, out);
}

}  // namespace oa4::content
