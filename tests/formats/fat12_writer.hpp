#pragma once

// Builds synthetic FAT12 floppy images in memory for the tests (no game data). Files are 8.3 names with '/'
// separated directories; only what the reader needs is written.
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::test {

struct FatEntry {
    std::string path;  // e.g. "MAP01/AV.DAT"
    std::vector<std::uint8_t> data;
};

struct FatGeometry {
    std::uint32_t sectors = 2880;  // 1.44 MB; 1440 gives 720 KB
    std::uint32_t sectors_per_cluster = 1;
    std::uint32_t root_entries = 224;
    std::uint32_t fat_sectors = 9;
    std::uint8_t media = 0xF0;
};

inline FatGeometry geometry_720k() {
    return {.sectors = 1440, .sectors_per_cluster = 2, .root_entries = 112, .fat_sectors = 3, .media = 0xF9};
}

inline std::vector<std::uint8_t> build_fat12(const std::vector<FatEntry>& files, std::string_view label = "",
                                             const FatGeometry& g = {}) {
    constexpr std::uint32_t kBps = 512;
    const std::uint32_t cluster_bytes = kBps * g.sectors_per_cluster;
    const std::uint32_t root_sectors = g.root_entries * 32 / kBps;
    const std::uint32_t data_sector = 1 + 2 * g.fat_sectors + root_sectors;
    std::vector<std::uint8_t> img(static_cast<std::size_t>(g.sectors) * kBps);
    auto put16 = [&](std::size_t at, std::uint32_t v) {
        img[at] = static_cast<std::uint8_t>(v);
        img[at + 1] = static_cast<std::uint8_t>(v >> 8U);
    };
    img[0] = 0xEB;
    img[1] = 0x3C;
    img[2] = 0x90;
    put16(11, kBps);
    img[13] = static_cast<std::uint8_t>(g.sectors_per_cluster);
    put16(14, 1);
    img[16] = 2;
    put16(17, g.root_entries);
    put16(19, g.sectors);
    img[21] = g.media;
    put16(22, g.fat_sectors);
    img[38] = 0x29;
    std::fill_n(img.begin() + 43, 11, static_cast<std::uint8_t>(' '));
    std::copy(label.begin(), label.end(), img.begin() + 43);
    img[510] = 0x55;
    img[511] = 0xAA;

    const std::uint32_t clusters = (g.sectors - data_sector) / g.sectors_per_cluster;
    std::vector<std::uint16_t> fat(clusters + 2, 0);
    fat[0] = static_cast<std::uint16_t>(0xF00U | g.media);
    fat[1] = 0xFFF;
    std::uint32_t next = 2;
    auto write_chain = [&](const std::vector<std::uint8_t>& data) -> std::uint16_t {
        const std::uint32_t n =
            std::max<std::uint32_t>(1, static_cast<std::uint32_t>((data.size() + cluster_bytes - 1) / cluster_bytes));
        const std::uint16_t first = static_cast<std::uint16_t>(next);
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::uint32_t c = next++;
            fat[c] = i + 1 < n ? static_cast<std::uint16_t>(c + 1) : std::uint16_t{0xFFF};
            const std::size_t from = static_cast<std::size_t>(i) * cluster_bytes;
            const std::size_t at =
                static_cast<std::size_t>(data_sector) * kBps + static_cast<std::size_t>(c - 2) * cluster_bytes;
            for (std::size_t k = 0; k < cluster_bytes && from + k < data.size(); ++k) {
                img[at + k] = data[from + k];
            }
        }
        return first;
    };
    auto entry = [](std::string_view name, std::uint8_t attr, std::uint16_t cluster, std::uint32_t size) {
        std::vector<std::uint8_t> e(32, 0);
        std::fill_n(e.begin(), 11, static_cast<std::uint8_t>(' '));
        const std::size_t dot = name.starts_with('.') ? std::string_view::npos : name.find('.');  // ".", ".."
        const std::string_view base = name.substr(0, dot);
        const std::string_view ext = dot == std::string_view::npos ? "" : name.substr(dot + 1);
        std::copy(base.begin(), base.end(), e.begin());
        std::copy(ext.begin(), ext.end(), e.begin() + 8);
        e[11] = attr;
        e[26] = static_cast<std::uint8_t>(cluster);
        e[27] = static_cast<std::uint8_t>(cluster >> 8U);
        for (std::size_t i = 0; i < 4; ++i) {
            e[28 + i] = static_cast<std::uint8_t>(size >> (8U * i));
        }
        return e;
    };

    struct Dir {
        std::map<std::string, Dir> dirs;
        std::vector<const FatEntry*> files;
    };
    Dir root;
    for (const FatEntry& f : files) {
        Dir* d = &root;
        std::string_view rest = f.path;
        for (std::size_t s = rest.find('/'); s != std::string_view::npos; s = rest.find('/')) {
            d = &d->dirs[std::string(rest.substr(0, s))];
            rest.remove_prefix(s + 1);
        }
        d->files.push_back(&f);
    }
    auto build_dir = [&](auto&& self, const Dir& d, std::uint16_t own, std::uint16_t parent,
                         bool is_root) -> std::vector<std::uint8_t> {
        std::vector<std::uint8_t> out;
        auto add = [&](const std::vector<std::uint8_t>& e) { out.insert(out.end(), e.begin(), e.end()); };
        if (is_root && !label.empty()) {
            add(entry(label, 0x08, 0, 0));
        }
        if (!is_root) {
            add(entry(".", 0x10, own, 0));
            add(entry("..", 0x10, parent, 0));
        }
        for (const auto& [name, sub] : d.dirs) {
            // The directory's own cluster is needed in its entry, so allocate it first.
            const std::uint16_t c = static_cast<std::uint16_t>(next);
            const std::vector<std::uint8_t> placeholder(cluster_bytes);
            write_chain(placeholder);
            const std::vector<std::uint8_t> content = self(self, sub, c, own, false);
            // Rewrite the cluster with the real directory (one cluster is enough for the tests).
            const std::size_t at =
                static_cast<std::size_t>(data_sector) * kBps + static_cast<std::size_t>(c - 2) * cluster_bytes;
            std::copy(content.begin(), content.end(), img.begin() + static_cast<std::ptrdiff_t>(at));
            add(entry(name, 0x10, c, 0));
        }
        for (const FatEntry* f : d.files) {
            const std::string name = f->path.substr(f->path.rfind('/') + 1);
            const std::uint16_t c = f->data.empty() ? std::uint16_t{0} : write_chain(f->data);
            add(entry(name, 0x20, c, static_cast<std::uint32_t>(f->data.size())));
        }
        return out;
    };
    const std::vector<std::uint8_t> root_dir = build_dir(build_dir, root, 0, 0, true);
    std::copy(root_dir.begin(), root_dir.end(),
              img.begin() + static_cast<std::ptrdiff_t>((1 + 2 * g.fat_sectors) * kBps));

    for (std::uint32_t copy = 0; copy < 2; ++copy) {
        const std::size_t base = static_cast<std::size_t>(1 + copy * g.fat_sectors) * kBps;
        for (std::size_t i = 0; i < fat.size(); ++i) {
            const std::size_t at = base + i * 3 / 2;
            if ((i & 1U) == 0) {
                img[at] = static_cast<std::uint8_t>(fat[i]);
                img[at + 1] = static_cast<std::uint8_t>((img[at + 1] & 0xF0U) | ((fat[i] >> 8U) & 0x0FU));
            } else {
                img[at] =
                    static_cast<std::uint8_t>((img[at] & 0x0FU) | ((static_cast<unsigned>(fat[i]) << 4U) & 0xF0U));
                img[at + 1] = static_cast<std::uint8_t>(fat[i] >> 4U);
            }
        }
    }
    return img;
}

}  // namespace oa4::test
