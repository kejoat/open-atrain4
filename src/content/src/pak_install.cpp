#include "pak_install.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <utility>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/pak.hpp"

namespace oa4::content::detail {

namespace {

constexpr std::size_t kChunk = std::size_t{1} << 20U;

std::string_view basename(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

bool is_pak(std::string_view path) {
    return basename(path).ends_with(".PAK");
}

// PAKINST.BAT unpacks MAP<n>.PAK inside MAP0<n> (n = 1..9), everything else into the game folder.
std::string target_folder(std::string_view pak) {
    const std::string_view name = basename(pak);
    if (name.size() == 8 && name.starts_with("MAP") && std::isdigit(static_cast<unsigned char>(name[3])) != 0) {
        return std::string{"MAP0"} + name[3] + "/";
    }
    return {};
}

// PAKINST.BAT: copy toto00.vo/B+toto01.vo/B+toto02.vo/B finfo15.voc, then deletes toto*.*.
bool is_voice_piece(std::string_view name) {
    return name.starts_with("TOTO") && name.ends_with(".VO");
}
constexpr std::string_view kJoinedVoice = "FINFO15.VOC";

class PakInstallSource final : public Source {
public:
    PakInstallSource(std::string name, std::string type, const std::vector<Disk>& disks) : type_(std::move(type)) {
        name_ = std::move(name);
        // Archive parts in disk order; other files: first disk wins.
        std::map<std::string, std::vector<const DiskFile*>, std::less<>> parts;
        std::map<std::string, const DiskFile*, std::less<>> plain;
        for (const Disk& disk : disks) {
            for (const DiskFile& f : disk) {
                if (is_pak(f.path)) {
                    parts[std::string{basename(f.path)}].push_back(&f);
                } else if (!plain.emplace(f.path, &f).second) {
                    OA4_LOG_WARN("content", "{}: '{}' is on several disks; using the first", name_, f.path);
                }
            }
        }
        for (auto& [pak_name, pieces] : parts) {
            load_pak(pak_name, pieces);
        }
        add_joined_voice();
        for (const auto& [path, f] : plain) {
            if (entries_.contains(path)) {
                OA4_LOG_WARN("content", "{}: '{}' is both an archive entry and a disk file; using the entry", name_,
                             path);
                continue;
            }
            entries_.emplace(path, Entry{.disk_file = *f});
            files_.push_back({.path = path, .size = f->size});
        }
        finish_listing();
        OA4_LOG_INFO("content", "installer source {}: {} archive(s), {} files after unpacking", name_, paks_.size(),
                     files_.size());
    }

    [[nodiscard]] std::string_view type() const noexcept override { return type_; }

    void read(const SourceFile& file, const ChunkSink& sink) const override {
        const auto it = entries_.find(file.path);
        if (it == entries_.end()) {
            throw ContentError(name_ + ": file '" + file.path + "' is not in the installer set");
        }
        const Entry& e = it->second;
        if (e.pieces.empty()) {
            e.disk_file.read(sink);
            return;
        }
        for (const auto& [pak, index] : e.pieces) {
            std::vector<std::uint8_t> data;
            try {
                data = paks_[pak].extract(paks_[pak].entries()[index]);
            } catch (const formats::FormatError& err) {
                throw ContentError(std::string("cannot unpack '") + file.path + "': " + err.what());
            }
            for (std::size_t done = 0; done < data.size(); done += kChunk) {
                sink(std::span<const std::uint8_t>(data).subspan(done, std::min(kChunk, data.size() - done)));
            }
        }
    }

private:
    struct Entry {
        std::vector<std::pair<std::size_t, std::size_t>> pieces{};  // (archive, entry); empty: a plain disk file
        DiskFile disk_file{};
    };

    void load_pak(const std::string& pak_name, const std::vector<const DiskFile*>& pieces) {
        std::vector<std::uint8_t> bytes;
        for (const DiskFile* f : pieces) {
            f->read(
                [&](std::span<const std::uint8_t> chunk) { bytes.insert(bytes.end(), chunk.begin(), chunk.end()); });
        }
        const std::string what =
            pak_name + (pieces.size() > 1 ? " (" + std::to_string(pieces.size()) + " parts)" : std::string{});
        try {
            paks_.push_back(formats::Pak::parse(std::move(bytes), what));
        } catch (const formats::FormatError& e) {
            throw ContentError(name_ + ": installer archive " + e.what());
        }
        const std::size_t pak = paks_.size() - 1;
        const std::string folder = target_folder(pak_name);
        const auto& list = paks_[pak].entries();
        for (std::size_t i = 0; i < list.size(); ++i) {
            const std::string path = normalize_path(folder + list[i].name);
            if (folder.empty() && is_voice_piece(path)) {
                voice_.emplace(path, std::pair{pak, i});
                continue;
            }
            if (!entries_.emplace(path, Entry{.pieces = {{pak, i}}}).second) {
                OA4_LOG_WARN("content", "{}: '{}' is in several archives; using the first", name_, path);
                continue;
            }
            files_.push_back({.path = path, .size = list[i].size});
        }
        OA4_LOG_DEBUG("content", "{}: {} with {} entries into '{}'", name_, what, list.size(), folder);
    }

    void add_joined_voice() {
        if (voice_.empty()) {
            return;
        }
        Entry joined;
        std::uint64_t size = 0;
        for (const auto& [path, piece] : voice_) {  // map order = TOTO00, TOTO01, ...
            joined.pieces.push_back(piece);
            size += paks_[piece.first].entries()[piece.second].size;
        }
        entries_.emplace(std::string{kJoinedVoice}, std::move(joined));
        files_.push_back({.path = std::string{kJoinedVoice}, .size = size});
    }

    std::string type_;
    std::vector<formats::Pak> paks_;
    std::map<std::string, std::pair<std::size_t, std::size_t>, std::less<>> voice_;
    std::map<std::string, Entry, std::less<>> entries_;
};

}  // namespace

bool is_pak_installer(const std::vector<Disk>& disks) {
    bool unpak = false;
    bool pak = false;
    for (const Disk& d : disks) {
        for (const DiskFile& f : d) {
            unpak = unpak || basename(f.path) == "UNPAK.EXE";
            pak = pak || is_pak(f.path);
        }
    }
    return unpak && pak;
}

std::unique_ptr<Source> make_pak_install_source(std::string name, std::string type, const std::vector<Disk>& disks) {
    OA4_LOG_SCOPE("PakInstall", "source={} disks={}", name, disks.size());
    return std::make_unique<PakInstallSource>(std::move(name), std::move(type), disks);
}

}  // namespace oa4::content::detail
