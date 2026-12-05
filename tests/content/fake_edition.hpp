#pragma once

// Fake editions for the content tests: a tiny "CD" (ISO 9660 + audio tracks, in memory) and a tiny "floppy" folder,
// with manifests built from their bytes. Everything is made up in code: no game data.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../formats/synthetic_disc.hpp"
#include "../test_tmp.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/disc_image.hpp"

namespace oa4::test {

namespace fs = std::filesystem;

struct FakeFile {
    std::string path;  // normalized
    content::FileKind kind = content::FileKind::game;
    Bytes data;
};

// AV.DAT stand-in: the map name sits at offset 0x20 (16 bytes, space-padded) like in the original.
inline Bytes av_dat(std::string_view name, std::uint8_t seed) {
    Bytes b(0x40, seed);
    std::ranges::fill(b.begin() + 0x20, b.begin() + 0x30, static_cast<std::uint8_t>(' '));
    std::ranges::copy(name, b.begin() + 0x20);
    return b;
}

inline Bytes pattern(std::size_t size, std::uint8_t seed) {
    Bytes b(size);
    for (std::size_t i = 0; i < size; ++i) {
        b[i] = static_cast<std::uint8_t>(seed + i * 31U + (i >> 7U));
    }
    return b;
}

// The fake CD: install folder HD/, two maps, a media file and an extra file; two audio tracks.
inline std::vector<FakeFile> cd_files() {
    using content::FileKind;
    return {
        {"HD/_.EXE", FileKind::game, pattern(5000, 1)},
        {"HD/GAME.DAT", FileKind::game, pattern(3000, 2)},
        {"HD/SAV01/SAV", FileKind::game, {}},
        {"INSTALL.EXE", FileKind::extra, pattern(700, 3)},
        {"MAP01/AV.DAT", FileKind::map, av_dat("BERLIN", 4)},
        {"MAP01/MA.DAT", FileKind::map, pattern(2048, 20)},
        {"MAP01/MB.DAT", FileKind::map, pattern(2048, 21)},
        {"MAP01/MH.DAT", FileKind::map, pattern(2048, 22)},
        {"MAP01/MR.DAT", FileKind::map, pattern(2048, 23)},
        {"MAP02/AV.DAT", FileKind::map, av_dat("GOTEBORG", 6)},
        {"MAP02/MA.DAT", FileKind::map, pattern(2048, 30)},
        {"MAP02/MB.DAT", FileKind::map, pattern(2048, 31)},
        {"MAP02/MH.DAT", FileKind::map, pattern(2048, 32)},
        {"MAP02/MR.DAT", FileKind::map, pattern(2048, 33)},
        {"NEWS.256", FileKind::media, pattern(4100, 8)},
    };
}

// The fake floppy: one own map (COMO) and one with the same grids (MA/MB/MH/MR) as the CD's MAP02 but
// another AV.DAT.
inline std::vector<FakeFile> floppy_files() {
    using content::FileKind;
    return {
        {"_.EXE", FileKind::game, pattern(4500, 11)},        {"README.TXT", FileKind::game, text_bytes("readme")},
        {"MAP01/AV.DAT", FileKind::map, av_dat("COME", 12)}, {"MAP01/MA.DAT", FileKind::map, pattern(2048, 50)},
        {"MAP01/MB.DAT", FileKind::map, pattern(2048, 51)},  {"MAP01/MH.DAT", FileKind::map, pattern(2048, 52)},
        {"MAP01/MR.DAT", FileKind::map, pattern(2048, 53)},  {"MAP03/AV.DAT", FileKind::map, av_dat("GOTEBORG", 14)},
        {"MAP03/MA.DAT", FileKind::map, pattern(2048, 30)},  {"MAP03/MB.DAT", FileKind::map, pattern(2048, 31)},
        {"MAP03/MH.DAT", FileKind::map, pattern(2048, 32)},  {"MAP03/MR.DAT", FileKind::map, pattern(2048, 33)},
    };
}

inline constexpr std::uint32_t kAudioSectors2 = 5;
inline constexpr std::uint32_t kAudioSectors3 = 3;

// ISO 9660 with the given files (directories created as needed; each directory fits one sector).
inline Bytes build_iso_tree(const std::vector<FakeFile>& files) {
    struct Dir {
        std::map<std::string, Dir> dirs;
        std::vector<const FakeFile*> files;
        std::uint32_t sector = 0;
    };
    Dir root;
    for (const FakeFile& f : files) {
        Dir* d = &root;
        std::string_view rest = f.path;
        for (std::size_t slash = rest.find('/'); slash != std::string_view::npos; slash = rest.find('/')) {
            d = &d->dirs[std::string{rest.substr(0, slash)}];
            rest.remove_prefix(slash + 1);
        }
        d->files.push_back(&f);
    }
    std::uint32_t next = 18;
    std::map<const FakeFile*, std::uint32_t> file_lba;
    auto assign_dirs = [&](auto&& self, Dir& d) -> void {
        d.sector = next++;
        for (auto& [name, sub] : d.dirs) {
            self(self, sub);
        }
    };
    assign_dirs(assign_dirs, root);
    for (const FakeFile& f : files) {
        file_lba[&f] = next;
        next += std::max<std::uint32_t>(1, static_cast<std::uint32_t>((f.data.size() + 2047) / 2048));
    }
    Bytes iso(static_cast<std::size_t>(next) * 2048);
    Bytes pvd(2048);
    pvd[0] = 1;
    const std::string_view magic = "CD001";
    std::ranges::copy(magic, pvd.begin() + 1);
    pvd[6] = 1;
    std::ranges::fill(pvd.begin() + 40, pvd.begin() + 72, static_cast<std::uint8_t>(' '));
    const std::string_view volume = "FAKE";
    std::ranges::copy(volume, pvd.begin() + 40);
    detail::put_both32(pvd, 80, next);
    pvd[129] = 0x08;
    pvd[130] = 0x08;
    const Bytes root_rec = detail::record("", root.sector, 2048, true, true);
    std::ranges::copy(root_rec, pvd.begin() + 156);
    detail::put(iso, 16, 0, pvd);
    Bytes term(2048);
    term[0] = 255;
    detail::put(iso, 17, 0, term);
    auto write_dirs = [&](auto&& self, const Dir& d, std::uint32_t parent) -> void {
        std::vector<Bytes> recs;
        recs.reserve(d.dirs.size() + d.files.size());
        for (const auto& [name, sub] : d.dirs) {
            recs.push_back(detail::record(name, sub.sector, 2048, true));
        }
        for (const FakeFile* f : d.files) {
            const std::string name = f->path.substr(f->path.rfind('/') + 1) + ";1";
            recs.push_back(detail::record(name, file_lba[f], static_cast<std::uint32_t>(f->data.size()), false));
            detail::put(iso, file_lba[f], 0, f->data);
        }
        detail::put_dir(iso, d.sector, parent, recs);
        for (const auto& [name, sub] : d.dirs) {
            self(self, sub, d.sector);
        }
    };
    write_dirs(write_dirs, root, root.sector);
    return iso;
}

inline std::string msf(std::uint32_t sector) {
    return std::format("{:02}:{:02}:{:02}", sector / (75 * 60), (sector / 75) % 60, sector % 75);
}

// The fake CD as a BIN/CUE image in memory: MODE1/2352 data track plus audio tracks 2 and 3.
inline formats::DiscImage fake_cd_image(const std::vector<FakeFile>& files, std::uint8_t audio_seed = 40) {
    const Bytes data = to_raw(build_iso_tree(files));
    const auto data_sectors = static_cast<std::uint32_t>(data.size() / 2352);
    Bytes bin = concat(concat(data, audio_pattern(kAudioSectors2, audio_seed)), audio_pattern(kAudioSectors3, 77));
    const std::string cue = std::format(
        "FILE \"fake.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 01 {}\n"
        "  TRACK 03 AUDIO\n    INDEX 01 {}\n",
        msf(data_sectors), msf(data_sectors + kAudioSectors2));
    auto source = std::make_shared<formats::MemorySource>("fake.bin", std::move(bin));
    return formats::read_cue(cue, "fake.cue", [source](const fs::path&) { return source; });
}

inline content::Edition make_edition(std::string id, std::string medium, int priority, std::string prefix,
                                     std::string exe, const std::vector<FakeFile>& files) {
    content::Edition ed;
    ed.id = std::move(id);
    ed.name = "Fake " + ed.id;
    ed.language = "en";
    ed.medium = std::move(medium);
    ed.priority = priority;
    ed.install_prefix = std::move(prefix);
    ed.exe_path = std::move(exe);
    for (const FakeFile& f : files) {
        ed.files.push_back({.path = f.path, .kind = f.kind, .size = f.data.size(), .sha256 = sha256_hex(f.data)});
        if (f.path == ed.exe_path) {
            ed.exe_size = f.data.size();
            ed.exe_sha256 = ed.files.back().sha256;
        }
    }
    std::ranges::sort(ed.files, {}, &content::ManifestFile::path);
    return ed;
}

inline content::Edition fake_cd_edition() {
    content::Edition ed = make_edition("test-cd", "cd", 10, "HD/", "HD/_.EXE", cd_files());
    ed.audio = {{.number = 2, .sectors = kAudioSectors2, .pcm_sha256 = sha256_hex(audio_pattern(kAudioSectors2, 40))},
                {.number = 3, .sectors = kAudioSectors3, .pcm_sha256 = sha256_hex(audio_pattern(kAudioSectors3, 77))}};
    return ed;
}

inline content::Edition fake_floppy_edition() {
    return make_edition("test-floppy", "floppy", 40, "", "_.EXE", floppy_files());
}

inline content::EditionDb fake_db() {
    content::EditionDb db;
    db.add(fake_cd_edition());
    db.add(fake_floppy_edition());
    return db;
}

// Unique folder below the current directory (the build folder under ctest), removed at the end of the test.
class TempDir {
public:
    explicit TempDir(std::string_view name) {
        static std::atomic<int> counter{0};
        path_ = oa4::test::unique_root("content-test-tmp", fs::current_path()) / std::format("{}-{}", name, counter++);
        fs::remove_all(path_);
        fs::create_directories(path_);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    TempDir& operator=(TempDir&&) = delete;
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    [[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
    fs::path path_;
};

inline void write_file(const fs::path& path, const Bytes& data) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes chars
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

inline Bytes read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Writes the files below `dir`; `strip` removes a prefix (an installed copy of the CD's HD/ folder), lower-case
// names imitate a floppy install.
inline void write_tree(const fs::path& dir, const std::vector<FakeFile>& files, std::string_view strip = "",
                       bool lower_case = false) {
    for (const FakeFile& f : files) {
        if (!f.path.starts_with(strip)) {
            continue;
        }
        std::string rel = f.path.substr(strip.size());
        if (lower_case) {
            for (char& c : rel) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
        }
        write_file(dir / rel, f.data);
    }
}

}  // namespace oa4::test
