#include "oa4/content/source.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <map>
#include <tuple>
#include <utility>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/fat12.hpp"
#include "oa4/formats/iso9660.hpp"
#include "pak_install.hpp"

namespace oa4::content {

namespace {

constexpr std::size_t kChunk = std::size_t{1} << 20U;

class ImageSource final : public Source {
public:
    explicit ImageSource(formats::Iso9660 fs) : fs_(std::move(fs)) {
        name_ = fs_.image().name();
        walk("", fs_.list("/"));
        finish_listing();
        OA4_LOG_INFO("content", "image source {}: volume '{}', {} files, {} tracks", name_, fs_.volume_id(),
                     files_.size(), fs_.image().tracks().size());
    }

    [[nodiscard]] std::string_view type() const noexcept override { return "image"; }
    [[nodiscard]] const formats::DiscImage* disc() const noexcept override { return &fs_.image(); }

    void read(const SourceFile& file, const ChunkSink& sink) const override {
        const auto it = entries_.find(file.path);
        if (it == entries_.end()) {
            throw ContentError(name_ + ": file '" + file.path + "' is not on the image");
        }
        const formats::IsoEntry& entry = it->second;
        std::vector<std::uint8_t> buf(std::min<std::size_t>(kChunk, entry.size));
        for (std::uint64_t done = 0; done < entry.size;) {
            const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), entry.size - done));
            const std::span<std::uint8_t> part(buf.data(), n);
            fs_.read_file_range(entry, done, part);
            sink(part);
            done += n;
        }
    }

private:
    void walk(const std::string& prefix, const std::vector<formats::IsoEntry>& entries) {
        for (const formats::IsoEntry& e : entries) {
            const std::string path = normalize_path(prefix + e.name);
            if (e.is_directory) {
                walk(path + "/", fs_.list(path));
            } else if (entries_.emplace(path, e).second) {
                files_.push_back({.path = path, .size = e.size});
            } else {
                OA4_LOG_WARN("content", "{}: duplicate entry '{}' ignored", name_, path);
            }
        }
    }

    formats::Iso9660 fs_;
    std::map<std::string, formats::IsoEntry, std::less<>> entries_;
};

// Opens the FAT12 images and sorts them into disk order: volume label, then name.
std::vector<formats::Fat12> open_disks(const std::vector<std::shared_ptr<const formats::ByteSource>>& disks) {
    std::vector<formats::Fat12> parsed;
    for (const auto& d : disks) {
        try {
            parsed.push_back(formats::Fat12::open(d));
        } catch (const formats::FormatError& e) {
            throw ContentError("floppy image " + std::string(e.what()));
        }
    }
    std::ranges::stable_sort(parsed, [](const formats::Fat12& a, const formats::Fat12& b) {
        return std::tie(a.volume_label(), a.name()) < std::tie(b.volume_label(), b.name());
    });
    return parsed;
}

std::string floppy_set_name(const std::vector<formats::Fat12>& disks) {
    std::string name = disks.front().name();
    if (disks.size() > 1) {
        name += " (+" + std::to_string(disks.size() - 1) + " more disk" + (disks.size() > 2 ? "s)" : ")");
    }
    return name;
}

// Streams `size` bytes of a FAT12 file in chunks.
void read_fat_file(const formats::Fat12& fs, const formats::FatFile& entry, const ChunkSink& sink) {
    std::vector<std::uint8_t> buf(std::min<std::size_t>(kChunk, entry.size));
    try {
        for (std::uint64_t done = 0; done < entry.size;) {
            const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), entry.size - done));
            const std::span<std::uint8_t> part(buf.data(), n);
            fs.read_file_range(entry, done, part);
            sink(part);
            done += n;
        }
    } catch (const formats::FormatError& e) {
        throw ContentError(std::string("floppy image ") + e.what());
    }
}

class FloppySource final : public Source {
public:
    explicit FloppySource(std::vector<formats::Fat12> parsed) {
        name_ = floppy_set_name(parsed);
        disks_ = std::move(parsed);
        for (std::size_t d = 0; d < disks_.size(); ++d) {
            for (std::size_t f = 0; f < disks_[d].files().size(); ++f) {
                const formats::FatFile& file = disks_[d].files()[f];
                const std::string path = normalize_path(file.path);
                if (entries_.emplace(path, std::pair{d, f}).second) {
                    files_.push_back({.path = path, .size = file.size});
                } else {
                    OA4_LOG_WARN("content", "{}: '{}' is on several disks; using the first ({})", name_, path,
                                 disks_[entries_[path].first].name());
                }
            }
        }
        finish_listing();
        OA4_LOG_INFO("content", "floppy source {}: {} disk(s), {} files", name_, disks_.size(), files_.size());
    }

    [[nodiscard]] std::string_view type() const noexcept override { return "floppy"; }

    void read(const SourceFile& file, const ChunkSink& sink) const override {
        const auto it = entries_.find(file.path);
        if (it == entries_.end()) {
            throw ContentError(name_ + ": file '" + file.path + "' is not on the disks");
        }
        const formats::Fat12& fs = disks_[it->second.first];
        read_fat_file(fs, fs.files()[it->second.second], sink);
    }

private:
    std::vector<formats::Fat12> disks_;
    std::map<std::string, std::pair<std::size_t, std::size_t>, std::less<>> entries_;
};

class FolderSource final : public Source {
public:
    explicit FolderSource(const std::filesystem::path& dir) : root_(dir) {
        name_ = log::path_str(dir);
        std::error_code ec;
        auto it = std::filesystem::recursive_directory_iterator(
            dir, std::filesystem::directory_options::skip_permission_denied, ec);
        if (ec) {
            throw ContentError("cannot read folder '" + name_ + "': " + ec.message());
        }
        for (; it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) {
                throw ContentError("error while listing folder '" + name_ + "': " + ec.message());
            }
            std::error_code fe;
            if (!it->is_regular_file(fe)) {
                continue;
            }
            const std::string path = normalize_path(log::path_str(it->path().lexically_relative(dir)));
            const std::uint64_t size = it->file_size(fe);
            if (fe) {
                throw ContentError("cannot get size of '" + log::path_str(it->path()) + "': " + fe.message());
            }
            if (paths_.emplace(path, it->path()).second) {
                files_.push_back({.path = path, .size = size});
            } else {
                // Only on case-sensitive file systems: two names that differ in case only.
                OA4_LOG_WARN("content", "{}: '{}' and '{}' differ only in case; using the first", name_,
                             log::path_str(paths_[path]), log::path_str(it->path()));
            }
        }
        if (ec) {
            throw ContentError("error while listing folder '" + name_ + "': " + ec.message());
        }
        finish_listing();
        OA4_LOG_INFO("content", "folder source {}: {} files", name_, files_.size());
    }

    [[nodiscard]] std::string_view type() const noexcept override { return "folder"; }

    void read(const SourceFile& file, const ChunkSink& sink) const override {
        const auto it = paths_.find(file.path);
        if (it == paths_.end()) {
            throw ContentError(name_ + ": file '" + file.path + "' is not in the folder");
        }
        std::ifstream in(it->second, std::ios::binary);
        if (!in) {
            throw ContentError("cannot open '" + log::path_str(it->second) + "' for reading");
        }
        std::vector<std::uint8_t> buf(kChunk);
        std::uint64_t total = 0;
        while (in) {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): istream reads chars
            in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
            const auto got = static_cast<std::size_t>(in.gcount());
            if (got > 0) {
                sink(std::span<const std::uint8_t>(buf.data(), got));
                total += got;
            }
        }
        if (in.bad() || total != file.size) {
            throw ContentError("reading '" + log::path_str(it->second) + "' failed after " + std::to_string(total) +
                               " of " + std::to_string(file.size) + " bytes (file changed or I/O error)");
        }
    }

private:
    std::filesystem::path root_;
    std::map<std::string, std::filesystem::path, std::less<>> paths_;
};

}  // namespace

const SourceFile* Source::find(std::string_view normalized_path) const noexcept {
    const auto it = std::ranges::lower_bound(files_, normalized_path, {}, &SourceFile::path);
    return it != files_.end() && it->path == normalized_path ? &*it : nullptr;
}

std::string Source::sha256(const SourceFile& file) const {
    Sha256 h;
    read(file, [&](std::span<const std::uint8_t> chunk) { h.update(chunk); });
    return to_hex(h.finish());
}

void Source::finish_listing() {
    std::ranges::sort(files_, {}, &SourceFile::path);
}

std::unique_ptr<Source> open_folder_source(const std::filesystem::path& dir) {
    auto folder = std::make_unique<FolderSource>(dir);
    // A folder with the copied disks of a floppy installer: the files of the root are the first disk, each sub folder
    // (by name) one more disk. A folder that already holds the game (_.EXE) is an installed game, not an installer.
    bool unpak = false;
    bool pak = false;
    for (const SourceFile& f : folder->files()) {
        if (f.path == "_.EXE" || f.path.ends_with("/_.EXE")) {
            return folder;
        }
        unpak = unpak || f.path == "UNPAK.EXE" || f.path.ends_with("/UNPAK.EXE");
        pak = pak || f.path.ends_with(".PAK");
    }
    if (!unpak || !pak) {
        return folder;
    }
    const std::shared_ptr<const Source> shared = std::move(folder);
    std::map<std::string, detail::Disk, std::less<>> by_folder;
    for (const SourceFile& f : shared->files()) {
        const std::size_t slash = f.path.find('/');
        const std::string disk = slash == std::string::npos ? std::string{} : f.path.substr(0, slash);
        by_folder[disk].push_back({.path = slash == std::string::npos ? f.path : f.path.substr(slash + 1),
                                   .size = f.size,
                                   .read = [shared, f](const ChunkSink& sink) { shared->read(f, sink); }});
    }
    std::vector<detail::Disk> disks;
    for (auto& [name, disk] : by_folder) {
        disks.push_back(std::move(disk));
    }
    return detail::make_pak_install_source(shared->name(), "folder", disks);
}

bool is_floppy_image_path(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".ima" || ext == ".vfd") {
        return true;
    }
    if (ext != ".img") {
        return false;
    }
    std::filesystem::path ccd = path;
    for (const char* e : {".ccd", ".CCD"}) {
        ccd.replace_extension(e);
        std::error_code ec;
        if (std::filesystem::exists(ccd, ec)) {
            return false;
        }
    }
    return true;
}

std::vector<std::filesystem::path> floppy_images_of(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_directory(path, ec)) {
        return is_floppy_image_path(path) ? std::vector{path} : std::vector<std::filesystem::path>{};
    }
    std::vector<std::filesystem::path> images;
    for (const auto& entry : std::filesystem::directory_iterator(path, ec)) {
        const std::filesystem::path& p = entry.path();
        std::string ext = p.extension().string();
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (entry.is_regular_file(ec) && is_floppy_image_path(p)) {
            images.push_back(p);
        } else if (ext != ".txt" && ext != ".nfo" && ext != ".diz") {
            return {};  // any other file or folder: a game folder, not a disk set
        }
    }
    std::ranges::sort(images);
    return images;
}

std::filesystem::path cd_image_in_folder(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> descriptors;
    std::vector<std::filesystem::path> isos;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        const std::filesystem::path& p = entry.path();
        std::string ext = p.extension().string();
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!entry.is_regular_file(ec)) {
            return {};  // a sub folder: a game folder
        }
        if (ext == ".cue" || ext == ".mds" || ext == ".ccd") {
            descriptors.push_back(p);
        } else if (ext == ".iso") {
            isos.push_back(p);
        } else if (ext != ".bin" && ext != ".mdf" && ext != ".img" && ext != ".sub" && ext != ".txt" && ext != ".nfo" &&
                   ext != ".diz" && ext != ".sbi" && ext != ".m3u") {
            return {};  // any other file: a game folder, not a disc dump
        }
    }
    if (descriptors.size() == 1 && isos.empty()) {
        return descriptors.front();
    }
    if (descriptors.empty() && isos.size() == 1) {
        return isos.front();
    }
    return {};
}

std::unique_ptr<Source> make_floppy_source(std::vector<std::shared_ptr<const formats::ByteSource>> disks) {
    if (disks.empty()) {
        throw ContentError("no floppy image given");
    }
    std::vector<formats::Fat12> parsed = open_disks(disks);
    // The disks of a floppy installer (UNPAK.EXE + *.PAK) are read as the folder the installer would leave.
    auto shared = std::make_shared<const std::vector<formats::Fat12>>(std::move(parsed));
    std::vector<detail::Disk> view(shared->size());
    for (std::size_t d = 0; d < shared->size(); ++d) {
        const auto& files = (*shared)[d].files();
        for (std::size_t f = 0; f < files.size(); ++f) {
            view[d].push_back({.path = normalize_path(files[f].path),
                               .size = files[f].size,
                               .read = [shared, d, f](const ChunkSink& sink) {
                                   read_fat_file((*shared)[d], (*shared)[d].files()[f], sink);
                               }});
        }
    }
    if (detail::is_pak_installer(view)) {
        return detail::make_pak_install_source(floppy_set_name(*shared), "floppy", view);
    }
    return std::make_unique<FloppySource>(std::vector<formats::Fat12>(*shared));
}

std::unique_ptr<Source> open_floppy_source(const std::vector<std::filesystem::path>& images) {
    std::vector<std::shared_ptr<const formats::ByteSource>> disks;
    try {
        for (const std::filesystem::path& p : images) {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(p, ec)) {
                throw ContentError("floppy image '" + log::path_str(p) + "' does not exist");
            }
            disks.push_back(std::make_shared<formats::FileSource>(p));
        }
    } catch (const formats::FormatError& e) {
        throw ContentError(std::string("cannot open floppy image: ") + e.what());
    }
    return make_floppy_source(std::move(disks));
}

std::unique_ptr<Source> make_image_source(formats::DiscImage image) {
    return std::make_unique<ImageSource>(formats::Iso9660::open(std::move(image)));
}

namespace {

// On Windows "D:" means the current folder of drive D; a CD drive is meant as its root.
std::filesystem::path drive_root(const std::filesystem::path& given) {
#ifdef _WIN32
    if (const std::wstring& w = given.native(); w.size() == 2 && w[1] == L':') {
        return given / "\\";
    }
#endif
    return given;
}

}  // namespace

std::unique_ptr<Source> open_source(const std::filesystem::path& given) {
    OA4_LOG_SCOPE("OpenSource", "path={}", log::path_str(given));
    const std::filesystem::path path = drive_root(given);
    std::error_code ec;
    const auto status = std::filesystem::status(path, ec);
    if (ec || !std::filesystem::exists(status)) {
        throw ContentError("source '" + log::path_str(path) + "' does not exist");
    }
    if (std::filesystem::is_directory(status)) {
        if (auto images = floppy_images_of(path); !images.empty()) {
            return open_floppy_source(images);
        }
        if (const std::filesystem::path image = cd_image_in_folder(path); !image.empty()) {
            return open_source(image);
        }
        return open_folder_source(path);
    }
    if (is_floppy_image_path(path)) {
        return open_floppy_source({path});
    }
    try {
        return make_image_source(formats::open_disc_image(path));
    } catch (const formats::FormatError& e) {
        throw ContentError("source '" + log::path_str(path) + "' is not a readable CD image: " + e.what());
    }
}

}  // namespace oa4::content
