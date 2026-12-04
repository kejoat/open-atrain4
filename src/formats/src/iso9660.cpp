#include "oa4/formats/iso9660.hpp"

#include <algorithm>
#include <cctype>

#include "detail.hpp"

namespace oa4::formats {

namespace {

constexpr std::uint32_t kPvdSector = 16;
constexpr std::size_t kMaxDirectorySize = 64U << 20;  // sanity limit against corrupt images

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint16_t>(d[o] | (d[o + 1] << 8));
}
std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint32_t>(d[o]) | (static_cast<std::uint32_t>(d[o + 1]) << 8) |
           (static_cast<std::uint32_t>(d[o + 2]) << 16) | (static_cast<std::uint32_t>(d[o + 3]) << 24);
}
std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint32_t>(d[o + 3]) | (static_cast<std::uint32_t>(d[o + 2]) << 8) |
           (static_cast<std::uint32_t>(d[o + 1]) << 16) | (static_cast<std::uint32_t>(d[o]) << 24);
}

// Both-endian 32-bit field (LE then BE); the two halves must agree.
std::uint32_t both32(std::span<const std::uint8_t> d, std::size_t o, const std::string& where, const char* field) {
    const std::uint32_t l = le32(d, o);
    const std::uint32_t b = be32(d, o + 4);
    if (l != b) {
        detail::fail(where, ": field ", field, " at offset ", detail::hex(o), ": little-endian value ", l,
                     " differs from big-endian value ", b);
    }
    return l;
}

std::string trim_right_spaces(std::string s) {
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    return s;
}

std::string upper(std::string_view s) {
    std::string r(s);
    std::ranges::transform(r, r.begin(),
                           [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
    return r;
}

std::vector<std::string_view> split_path(std::string_view path) {
    std::vector<std::string_view> parts;
    std::size_t pos = 0;
    while (pos <= path.size()) {
        std::size_t end = path.find_first_of("/\\", pos);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        if (end > pos) {
            parts.push_back(path.substr(pos, end - pos));
        }
        pos = end + 1;
    }
    return parts;
}

// Parses a 33+ byte directory record into `out`; the identifier "." / ".." are flagged via `special`.
IsoEntry parse_record(std::span<const std::uint8_t> r, const std::string& where, bool& special) {
    IsoEntry e;
    const std::size_t id_len = r[32];
    if (33 + id_len > r.size()) {
        detail::fail(where, ": identifier length ", id_len, " does not fit the record length ", r.size());
    }
    e.lba = both32(r, 2, where, "extent location");
    e.size = both32(r, 10, where, "data length");
    e.date = {.year = 1900 + r[18],
              .month = r[19],
              .day = r[20],
              .hour = r[21],
              .minute = r[22],
              .second = r[23],
              .utc_offset_quarters = static_cast<std::int8_t>(r[24])};
    const unsigned flags = r[25];
    e.is_directory = (flags & 0x02U) != 0;
    if ((flags & 0x80U) != 0) {
        detail::fail(where, ": multi-extent file (flags ", detail::hex(flags), ") is not supported");
    }
    special = id_len == 1 && (r[33] == 0 || r[33] == 1);
    std::string name(reinterpret_cast<const char*>(r.data() + 33), id_len);
    if (!e.is_directory) {
        if (const auto semi = name.rfind(';'); semi != std::string::npos) {
            name.erase(semi);
        }
        if (!name.empty() && name.back() == '.') {
            name.pop_back();
        }
    }
    e.name = std::move(name);
    return e;
}

}  // namespace

Iso9660 Iso9660::open(DiscImage image, int track_number) {
    const Track* t = track_number == 0 ? image.first_data_track() : image.find_track(track_number);
    if (t == nullptr || t->is_audio()) {
        detail::fail(image.name(), ": no data track",
                     track_number == 0 ? std::string() : " with number " + std::to_string(track_number));
    }
    const std::uint32_t start = t->start_lba;
    const std::uint32_t track_len = t->length;
    Iso9660 fs(std::move(image), *t);
    const std::string where = fs.image_.name() + ": volume descriptor at sector " + std::to_string(kPvdSector);
    if (track_len <= kPvdSector) {
        detail::fail(where, ": track has only ", track_len, " sectors");
    }
    const auto pvd = fs.image_.read_data_sector(start + kPvdSector);
    static constexpr std::string_view kMagic = "CD001";
    if (pvd[0] != 1 ||
        !std::equal(kMagic.begin(), kMagic.end(), pvd.begin() + 1,
                    [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; }) ||
        pvd[6] != 1) {
        detail::fail(where, ": not a primary volume descriptor (type ", static_cast<unsigned>(pvd[0]),
                     ", identifier bytes ", static_cast<unsigned>(pvd[1]), " ", static_cast<unsigned>(pvd[2]), " ",
                     static_cast<unsigned>(pvd[3]), ", version ", static_cast<unsigned>(pvd[6]),
                     "; expected 1, 'CD001', 1)");
    }
    fs.volume_id_ = trim_right_spaces(std::string(reinterpret_cast<const char*>(pvd.data() + 40), 32));
    fs.volume_sectors_ = both32(pvd, 80, where, "volume space size");
    const std::uint32_t block = le16(pvd, 128);
    if (block != kUserSectorSize || le16(pvd, 130) != static_cast<std::uint16_t>((block >> 8) | (block << 8))) {
        detail::fail(where, ": logical block size ", block, " at offset 128 (only 2048 is supported)");
    }
    const std::span<const std::uint8_t> root(pvd.data() + 156, 34);
    if (root[0] != 34 || (root[25] & 0x02U) == 0) {
        detail::fail(where, ": root directory record at offset 156 is invalid (length ", static_cast<unsigned>(root[0]),
                     ", flags ", detail::hex(root[25]), ")");
    }
    bool special = false;
    fs.root_ = parse_record(root, where + ", root record", special);
    fs.root_.name.clear();
    return fs;
}

std::vector<std::uint8_t> Iso9660::read_extent(std::uint32_t lba, std::uint32_t size) const {
    const std::uint64_t sectors = (static_cast<std::uint64_t>(size) + kUserSectorSize - 1) / kUserSectorSize;
    if (static_cast<std::uint64_t>(lba) + sectors > track_length_) {  // also bounds the allocation below
        detail::fail(image_.name(), ": extent at sector ", lba, " with ", size, " bytes (", sectors,
                     " sectors) lies beyond the data track (", track_length_, " sectors)");
    }
    std::vector<std::uint8_t> out(size);
    std::array<std::uint8_t, kUserSectorSize> sector{};
    for (std::size_t done = 0; done < size; done += kUserSectorSize) {
        const std::uint64_t sec = static_cast<std::uint64_t>(track_start_) + lba + done / kUserSectorSize;
        if (sec > 0xFFFFFFFFULL) {
            detail::fail(image_.name(), ": extent sector ", sec, " out of range");
        }
        image_.read_data_sector(static_cast<std::uint32_t>(sec), sector);
        std::copy_n(sector.begin(), std::min<std::size_t>(kUserSectorSize, size - done),
                    out.begin() + static_cast<std::ptrdiff_t>(done));
    }
    return out;
}

std::vector<IsoEntry> Iso9660::parse_directory(const IsoEntry& dir) const {
    if (dir.size > kMaxDirectorySize) {
        detail::fail(image_.name(), ": directory '", dir.name, "' at sector ", dir.lba, " claims ", dir.size,
                     " bytes (limit ", kMaxDirectorySize, ")");
    }
    const auto data = read_extent(dir.lba, dir.size);
    std::vector<IsoEntry> entries;
    std::size_t pos = 0;
    while (pos < data.size()) {
        const std::size_t len = data[pos];
        if (len == 0) {  // padding up to the next sector boundary
            pos = (pos / kUserSectorSize + 1) * kUserSectorSize;
            continue;
        }
        const std::string where = image_.name() + ": directory at sector " + std::to_string(dir.lba) +
                                  ", record at offset " + detail::hex(pos);
        if (len < 34 || pos + len > data.size() || (pos % kUserSectorSize) + len > kUserSectorSize) {
            detail::fail(where, ": record length ", len, " is invalid (minimum 34, must stay inside its sector)");
        }
        bool special = false;
        IsoEntry e = parse_record(std::span<const std::uint8_t>(data).subspan(pos, len), where, special);
        if (!special) {
            entries.push_back(std::move(e));
        }
        pos += len;
    }
    return entries;
}

std::optional<IsoEntry> Iso9660::find(std::string_view path) const {
    IsoEntry cur = root_;
    for (const std::string_view part : split_path(path)) {
        if (!cur.is_directory) {
            return std::nullopt;
        }
        const std::string want = upper(part);
        const auto entries = parse_directory(cur);
        const auto it = std::ranges::find_if(entries, [&](const IsoEntry& e) { return upper(e.name) == want; });
        if (it == entries.end()) {
            return std::nullopt;
        }
        cur = *it;
    }
    return cur;
}

std::vector<IsoEntry> Iso9660::list(std::string_view path) const {
    const auto e = find(path);
    if (!e) {
        detail::fail(image_.name(), ": path '", path, "' not found");
    }
    if (!e->is_directory) {
        detail::fail(image_.name(), ": '", path, "' is a file, not a directory");
    }
    return parse_directory(*e);
}

std::vector<std::uint8_t> Iso9660::read_file(const IsoEntry& entry) const {
    if (entry.is_directory) {
        detail::fail(image_.name(), ": '", entry.name, "' is a directory, not a file");
    }
    return read_extent(entry.lba, entry.size);
}

void Iso9660::read_file_range(const IsoEntry& entry, std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (entry.is_directory) {
        detail::fail(image_.name(), ": '", entry.name, "' is a directory, not a file");
    }
    if (offset > entry.size || out.size() > entry.size - offset) {
        detail::fail(image_.name(), ": range ", offset, "+", out.size(), " lies outside file '", entry.name, "' (",
                     entry.size, " bytes)");
    }
    const std::uint64_t file_sectors = (std::uint64_t{entry.size} + kUserSectorSize - 1) / kUserSectorSize;
    if (std::uint64_t{entry.lba} + file_sectors > track_length_) {
        detail::fail(image_.name(), ": file '", entry.name, "' at sector ", entry.lba, " (", file_sectors,
                     " sectors) lies beyond the data track (", track_length_, " sectors)");
    }
    std::array<std::uint8_t, kUserSectorSize> sector{};
    std::size_t done = 0;
    while (done < out.size()) {
        const std::uint64_t pos = offset + done;
        const std::uint64_t sec = std::uint64_t{track_start_} + entry.lba + pos / kUserSectorSize;
        const auto in_sector = static_cast<std::size_t>(pos % kUserSectorSize);
        const std::size_t take = std::min<std::size_t>(kUserSectorSize - in_sector, out.size() - done);
        image_.read_data_sector(static_cast<std::uint32_t>(sec), sector);
        std::copy_n(sector.begin() + static_cast<std::ptrdiff_t>(in_sector), take,
                    out.begin() + static_cast<std::ptrdiff_t>(done));
        done += take;
    }
}

std::vector<std::uint8_t> Iso9660::read_file(std::string_view path) const {
    const auto e = find(path);
    if (!e) {
        detail::fail(image_.name(), ": file '", path, "' not found");
    }
    return read_file(*e);
}

}  // namespace oa4::formats
