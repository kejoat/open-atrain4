#include "oa4/content/source.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <utility>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/iso9660.hpp"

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
    return std::make_unique<FolderSource>(dir);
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
        return open_folder_source(path);
    }
    try {
        return make_image_source(formats::open_disc_image(path));
    } catch (const formats::FormatError& e) {
        throw ContentError("source '" + log::path_str(path) + "' is not a readable CD image: " + e.what());
    }
}

}  // namespace oa4::content
