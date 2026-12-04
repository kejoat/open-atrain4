// Readers that turn CUE, MDS, CCD and ISO descriptions into a DiscImage track list.
#include <algorithm>
#include <cctype>
#include <charconv>
#include <optional>
#include <utility>

#include "detail.hpp"
#include "oa4/formats/disc_image.hpp"

namespace oa4::formats {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMaxTextSize = 1U << 20;        // cue/ccd files are tiny; refuse anything larger
constexpr std::size_t kMaxDescriptorSize = 1U << 24;  // MDS

std::string lower(std::string_view s) {
    std::string r(s);
    std::ranges::transform(r, r.begin(),
                           [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return r;
}

std::string_view trim(std::string_view s) {
    const auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && is_space(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && is_space(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

// Splits text into lines (any of \n, \r\n, \r) and drops a UTF-8 BOM.
std::vector<std::string_view> split_lines(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t end = text.find_first_of("\r\n", pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        lines.push_back(text.substr(pos, end - pos));
        if (end < text.size() && text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n') {
            ++end;
        }
        pos = end + 1;
    }
    return lines;
}

std::optional<std::uint32_t> parse_uint(std::string_view s) {
    std::uint32_t v = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || ptr != s.data() + s.size()) {
        return std::nullopt;
    }
    return v;
}

std::optional<std::int64_t> parse_int(std::string_view s) {
    std::int64_t v = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || ptr != s.data() + s.size()) {
        return std::nullopt;
    }
    return v;
}

std::string read_text(const fs::path& path) {
    const FileSource src(path);
    if (src.size() > kMaxTextSize) {
        detail::fail(path.string(), ": file is ", src.size(), " bytes, too large for a control file (limit ",
                     kMaxTextSize, ")");
    }
    const auto bytes = src.read_vector(0, static_cast<std::size_t>(src.size()));
    return {bytes.begin(), bytes.end()};
}

// Finds `dir/name` ignoring case (cue sheets written on Windows are opened on Linux).
fs::path resolve_existing(const fs::path& wanted) {
    std::error_code ec;
    if (fs::exists(wanted, ec)) {
        return wanted;
    }
    const fs::path dir = wanted.has_parent_path() ? wanted.parent_path() : fs::path(".");
    const std::string want = lower(wanted.filename().string());
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (lower(entry.path().filename().string()) == want) {
            return entry.path();
        }
    }
    return wanted;  // caller reports the open error with the original name
}

fs::path sibling(const fs::path& path, std::string_view extension) {
    fs::path p = path;
    p.replace_extension(std::string(extension));
    return resolve_existing(p);
}

// ---- CUE ---------------------------------------------------------------------------------------------------

struct CueFile {
    std::shared_ptr<const ByteSource> source;
};

struct CueTrack {
    int number = 0;
    TrackMode mode = TrackMode::Audio;
    std::uint32_t stride = 0;
    std::size_t file = 0;
    std::optional<std::uint32_t> index0;
    std::optional<std::uint32_t> index1;
    std::uint32_t virtual_pregap = 0;
};

// Splits one cue line into words; a double-quoted word may contain spaces.
std::vector<std::string> cue_words(std::string_view line, const std::string& where) {
    std::vector<std::string> words;
    std::size_t i = 0;
    while (i < line.size()) {
        if (line[i] == ' ' || line[i] == '\t') {
            ++i;
        } else if (line[i] == '"') {
            const std::size_t close = line.find('"', i + 1);
            if (close == std::string_view::npos) {
                detail::fail(where, ": unterminated quote");
            }
            words.emplace_back(line.substr(i + 1, close - i - 1));
            i = close + 1;
        } else {
            std::size_t j = i;
            while (j < line.size() && line[j] != ' ' && line[j] != '\t') {
                ++j;
            }
            words.emplace_back(line.substr(i, j - i));
            i = j;
        }
    }
    return words;
}

std::uint32_t parse_msf(const std::string& text, const std::string& where) {
    std::array<std::uint32_t, 3> part{};
    std::string_view rest = text;
    for (std::size_t n = 0; n < 3; ++n) {
        const std::size_t colon = rest.find(':');
        const bool last = n == 2;
        if (last == (colon != std::string_view::npos)) {
            detail::fail(where, ": '", text, "' is not a time in mm:ss:ff form");
        }
        const auto v = parse_uint(rest.substr(0, colon));
        if (!v) {
            detail::fail(where, ": '", text, "' is not a time in mm:ss:ff form");
        }
        part[n] = *v;
        rest = last ? std::string_view() : rest.substr(colon + 1);
    }
    if (part[0] > 99999 || part[1] >= 60 || part[2] >= kSectorsPerSecond) {
        detail::fail(where, ": time '", text, "' out of range (seconds < 60, frames < 75)");
    }
    return (part[0] * 60 + part[1]) * kSectorsPerSecond + part[2];
}

}  // namespace

SourceOpener file_opener() {
    return [](const fs::path& p) -> std::shared_ptr<const ByteSource> {
        return std::make_shared<FileSource>(resolve_existing(p));
    };
}

DiscImage read_iso(std::shared_ptr<const ByteSource> iso) {
    if (!iso) {
        detail::fail("ISO image: no data source");
    }
    const std::uint64_t size = iso->size();
    if (size == 0 || size % kUserSectorSize != 0) {
        detail::fail(iso->name(), ": size ", size, " is not a multiple of the 2048-byte sector size");
    }
    if (size / kUserSectorSize > 0xFFFFFFFFULL) {
        detail::fail(iso->name(), ": too many sectors (", size / kUserSectorSize, ")");
    }
    Track t;
    t.number = 1;
    t.mode = TrackMode::Mode1Cooked;
    t.length = static_cast<std::uint32_t>(size / kUserSectorSize);
    t.sector_size = kUserSectorSize;
    t.source = iso;
    const std::string name = iso->name();
    return DiscImage(name, {std::move(t)});
}

DiscImage read_cue(std::string_view cue_text, const fs::path& cue_path, const SourceOpener& opener) {
    const std::string cue_name = cue_path.string();
    std::vector<CueFile> files;
    std::vector<CueTrack> tracks;
    const auto lines = split_lines(cue_text);
    for (std::size_t n = 0; n < lines.size(); ++n) {
        const std::string where = cue_name + ":" + std::to_string(n + 1);
        const auto words = cue_words(trim(lines[n]), where);
        if (words.empty()) {
            continue;
        }
        const std::string cmd = lower(words[0]);
        if (cmd == "file") {
            if (words.size() != 3) {
                detail::fail(where, ": FILE needs a name and a type, found ", words.size() - 1, " arguments");
            }
            if (lower(words[2]) != "binary") {
                detail::fail(where, ": FILE type '", words[2], "' is not supported (only BINARY)");
            }
            const fs::path dir = cue_path.has_parent_path() ? cue_path.parent_path() : fs::path();
            files.push_back({opener(dir / fs::path(words[1]))});
        } else if (cmd == "track") {
            if (words.size() != 3 || files.empty()) {
                detail::fail(where, ": TRACK must follow a FILE and have a number and a type");
            }
            const auto num = parse_uint(words[1]);
            if (!num || *num < 1 || *num > 99) {
                detail::fail(where, ": bad track number '", words[1], "'");
            }
            CueTrack t;
            t.number = static_cast<int>(*num);
            t.file = files.size() - 1;
            const std::string type = lower(words[2]);
            if (type == "audio") {
                t.mode = TrackMode::Audio;
                t.stride = kRawSectorSize;
            } else if (type == "mode1/2048") {
                t.mode = TrackMode::Mode1Cooked;
                t.stride = kUserSectorSize;
            } else if (type == "mode1/2352") {
                t.mode = TrackMode::Mode1Raw;
                t.stride = kRawSectorSize;
            } else if (type == "mode2/2352") {
                t.mode = TrackMode::Mode2Raw;
                t.stride = kRawSectorSize;
            } else {
                detail::fail(where, ": track type '", words[2], "' is not supported");
            }
            tracks.push_back(t);
        } else if (cmd == "index" || cmd == "pregap") {
            if (tracks.empty()) {
                detail::fail(where, ": ", words[0], " before any TRACK");
            }
            CueTrack& t = tracks.back();
            if (cmd == "pregap") {
                if (words.size() != 2) {
                    detail::fail(where, ": PREGAP needs one time argument");
                }
                t.virtual_pregap = parse_msf(words[1], where);
            } else {
                if (words.size() != 3) {
                    detail::fail(where, ": INDEX needs a number and a time");
                }
                const auto idx = parse_uint(words[1]);
                const std::uint32_t frames = parse_msf(words[2], where);
                if (!idx) {
                    detail::fail(where, ": bad index number '", words[1], "'");
                }
                if (*idx == 0U) {
                    t.index0 = frames;
                } else if (*idx == 1U) {
                    t.index1 = frames;
                }  // INDEX 02+ (sub-indexes) are irrelevant for the data layout
            }
        }
        // Other commands (REM, TITLE, PERFORMER, FLAGS, CATALOG, ISRC, POSTGAP, CDTEXTFILE) are ignored.
    }
    if (tracks.empty()) {
        detail::fail(cue_name, ": no TRACK entries found");
    }

    std::vector<Track> out;
    std::uint32_t base = 0;  // disc LBA of the first sector of the current file
    for (std::size_t f = 0; f < files.size(); ++f) {
        std::vector<const CueTrack*> in_file;
        for (const CueTrack& t : tracks) {
            if (t.file == f) {
                in_file.push_back(&t);
            }
        }
        const ByteSource& src = *files[f].source;
        if (in_file.empty()) {
            detail::fail(cue_name, ": FILE ", src.name(), " has no tracks");
        }
        const std::uint32_t stride = in_file.front()->stride;
        for (const CueTrack* t : in_file) {
            if (t->stride != stride) {
                detail::fail(cue_name, ": track ", t->number, " has sector size ", t->stride, " but track ",
                             in_file.front()->number, " in the same file has ", stride);
            }
        }
        if (src.size() % stride != 0) {
            detail::fail(src.name(), ": size ", src.size(), " is not a multiple of the sector size ", stride,
                         " given by the cue sheet");
        }
        const std::uint64_t file_sectors64 = src.size() / stride;
        if (file_sectors64 > 0x7FFFFFFFULL) {
            detail::fail(src.name(), ": too many sectors (", file_sectors64, ")");
        }
        const auto file_sectors = static_cast<std::uint32_t>(file_sectors64);
        std::uint32_t shift = 0;
        for (std::size_t i = 0; i < in_file.size(); ++i) {
            const CueTrack& t = *in_file[i];
            if (!t.index1) {
                detail::fail(cue_name, ": track ", t.number, " has no INDEX 01");
            }
            shift += t.virtual_pregap;
            const std::uint32_t end_frame =
                i + 1 < in_file.size() ? in_file[i + 1]->index0.value_or(in_file[i + 1]->index1.value_or(file_sectors))
                                       : file_sectors;
            if (*t.index1 >= end_frame || end_frame > file_sectors) {
                detail::fail(cue_name, ": track ", t.number, " has INDEX 01 at sector ", *t.index1,
                             " but its data ends at sector ", end_frame, " of ", src.name(), " (", file_sectors,
                             " sectors)");
            }
            Track tr;
            tr.number = t.number;
            tr.mode = t.mode;
            tr.start_lba = base + shift + *t.index1;
            tr.length = end_frame - *t.index1;
            tr.pregap = t.virtual_pregap + (t.index0 ? *t.index1 - *t.index0 : 0);
            tr.source = files[f].source;
            tr.file_offset = static_cast<std::uint64_t>(*t.index1) * stride;
            tr.sector_size = stride;
            out.push_back(std::move(tr));
        }
        base += shift + file_sectors;
    }
    return DiscImage(cue_name, std::move(out));
}

// ---- MDS -----------------------------------------------------------------------------------------------------

namespace {

// Bounds-checked little-endian field access with the field name for error messages.
class MdsReader {
public:
    MdsReader(const ByteSource& src, std::vector<std::uint8_t> bytes) : name_(src.name()), d_(std::move(bytes)) {}

    template <class T>
    T get(std::uint64_t off, const char* field) const {
        if (off > d_.size() || sizeof(T) > d_.size() - off) {
            detail::fail(name_, ": field ", field, " at offset ", detail::hex(off), " is outside the file (size ",
                         d_.size(), ")");
        }
        T v = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            v = static_cast<T>(v | (static_cast<T>(d_[static_cast<std::size_t>(off) + i]) << (8 * i)));
        }
        return v;
    }
    [[nodiscard]] std::uint64_t size() const { return d_.size(); }
    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] std::uint8_t byte(std::uint64_t off, const char* field) const {
        return get<std::uint8_t>(off, field);
    }

private:
    std::string name_;
    std::vector<std::uint8_t> d_;
};

}  // namespace

DiscImage read_mds(const ByteSource& mds, std::shared_ptr<const ByteSource> mdf) {
    if (!mdf) {
        detail::fail(mds.name(), ": no .mdf data source");
    }
    if (mds.size() > kMaxDescriptorSize) {
        detail::fail(mds.name(), ": file is ", mds.size(), " bytes, too large for an MDS descriptor");
    }
    const MdsReader r(mds, mds.read_vector(0, static_cast<std::size_t>(mds.size())));
    static constexpr std::string_view kSignature = "MEDIA DESCRIPTOR";
    if (r.size() < 0x58) {
        detail::fail(mds.name(), ": only ", r.size(), " bytes, too short for an MDS header (0x58)");
    }
    for (std::size_t i = 0; i < kSignature.size(); ++i) {
        if (r.byte(i, "signature") != static_cast<std::uint8_t>(kSignature[i])) {
            detail::fail(mds.name(), ": offset 0x0: signature is not 'MEDIA DESCRIPTOR' (byte ", i, " is ",
                         static_cast<unsigned>(r.byte(i, "signature")), ")");
        }
    }
    const unsigned major = r.byte(0x10, "version major");
    const unsigned minor = r.byte(0x11, "version minor");
    if (major != 1) {
        detail::fail(mds.name(), ": offset 0x10: unsupported MDS version ", major, ".", minor, " (expected 1.x)");
    }
    const auto sessions = r.get<std::uint16_t>(0x14, "session count");
    if (sessions != 1) {
        detail::fail(mds.name(), ": offset 0x14: ", sessions, " sessions, only single-session images are supported");
    }
    const auto session_off = r.get<std::uint32_t>(0x50, "session block offset");
    const unsigned num_blocks = r.byte(static_cast<std::uint64_t>(session_off) + 10, "track block count");
    const auto tracks_off = r.get<std::uint32_t>(static_cast<std::uint64_t>(session_off) + 20, "track blocks offset");

    std::vector<Track> out;
    for (unsigned i = 0; i < num_blocks; ++i) {
        const std::uint64_t o = static_cast<std::uint64_t>(tracks_off) + i * 80ULL;
        const unsigned mode = r.byte(o, "track mode");
        const unsigned point = r.byte(o + 4, "track point");
        if (point > 99) {
            continue;  // lead-in entries 0xA0..0xA2
        }
        if (point == 0) {
            detail::fail(mds.name(), ": offset ", detail::hex(o + 4), ": track point 0 in block ", i);
        }
        Track t;
        t.number = static_cast<int>(point);
        switch (mode) {
            case 0xA9:
                t.mode = TrackMode::Audio;
                break;
            case 0xAA:
                t.mode = TrackMode::Mode1Raw;
                break;
            case 0xAB:
            case 0xAC:
            case 0xAD:
                t.mode = TrackMode::Mode2Raw;
                break;
            default:
                detail::fail(mds.name(), ": offset ", detail::hex(o), ": track ", point, " has unknown mode ",
                             detail::hex(mode), " (known: 0xA9 audio, 0xAA mode 1, 0xAB-0xAD mode 2)");
        }
        const auto extra = r.get<std::uint32_t>(o + 12, "extra block offset");
        t.sector_size = r.get<std::uint16_t>(o + 16, "sector size");
        t.start_lba = r.get<std::uint32_t>(o + 36, "start sector");
        t.file_offset = r.get<std::uint64_t>(o + 40, "start offset");
        t.pregap = r.get<std::uint32_t>(static_cast<std::uint64_t>(extra), "pregap");
        t.length = r.get<std::uint32_t>(static_cast<std::uint64_t>(extra) + 4, "length");
        t.source = mdf;
        out.push_back(std::move(t));
    }
    if (out.empty()) {
        detail::fail(mds.name(), ": no track blocks (", num_blocks, " blocks at offset ", detail::hex(tracks_off), ")");
    }
    std::ranges::sort(out, {}, &Track::number);
    return DiscImage(mds.name(), std::move(out));
}

// ---- CCD -----------------------------------------------------------------------------------------------------

DiscImage read_ccd(std::string_view ccd_text, std::string_view ccd_name, std::shared_ptr<const ByteSource> img) {
    const std::string name(ccd_name);
    if (!img) {
        detail::fail(name, ": no .img data source");
    }
    if (img->size() % kRawSectorSize != 0) {
        detail::fail(img->name(), ": size ", img->size(), " is not a multiple of 2352");
    }
    const std::uint64_t total64 = img->size() / kRawSectorSize;
    if (total64 > 0x7FFFFFFFULL) {
        detail::fail(img->name(), ": too many sectors (", total64, ")");
    }
    const auto total = static_cast<std::uint32_t>(total64);

    struct CcdTrack {
        int number = 0;
        std::optional<std::int64_t> mode;
        std::optional<std::int64_t> index0;
        std::optional<std::int64_t> index1;
    };
    std::vector<CcdTrack> tracks;
    CcdTrack* current = nullptr;
    const auto lines = split_lines(ccd_text);
    for (std::size_t n = 0; n < lines.size(); ++n) {
        const std::string where = name + ":" + std::to_string(n + 1);
        const std::string_view line = trim(lines[n]);
        if (line.empty() || line.front() == ';') {
            continue;
        }
        if (line.front() == '[') {
            if (line.back() != ']') {
                detail::fail(where, ": unterminated section header '", line, "'");
            }
            const std::string sec = lower(line.substr(1, line.size() - 2));
            current = nullptr;
            if (sec.starts_with("track ")) {
                const auto num = parse_uint(trim(std::string_view(sec).substr(6)));
                if (!num || *num < 1 || *num > 99) {
                    detail::fail(where, ": bad track section '", line, "'");
                }
                tracks.push_back({static_cast<int>(*num), {}, {}, {}});
                current = &tracks.back();
            }
            continue;
        }
        if (current == nullptr) {
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            detail::fail(where, ": expected key=value, found '", line, "'");
        }
        const std::string key = lower(trim(line.substr(0, eq)));
        const auto value = parse_int(trim(line.substr(eq + 1)));
        if (key != "mode" && key != "index 0" && key != "index 1") {
            continue;
        }
        if (!value) {
            detail::fail(where, ": value of '", key, "' is not a number: '", trim(line.substr(eq + 1)), "'");
        }
        (key == "mode" ? current->mode : key == "index 0" ? current->index0 : current->index1) = *value;
    }
    if (tracks.empty()) {
        detail::fail(name, ": no [TRACK n] sections found");
    }
    std::ranges::sort(tracks, {}, &CcdTrack::number);

    std::vector<Track> out;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const CcdTrack& t = tracks[i];
        if (!t.mode || !t.index1) {
            detail::fail(name, ": [TRACK ", t.number, "] lacks MODE or INDEX 1");
        }
        if (*t.mode < 0 || *t.mode > 2) {
            detail::fail(name, ": [TRACK ", t.number, "] MODE=", *t.mode, " (expected 0 audio, 1 mode 1, 2 mode 2)");
        }
        const auto next_start = [&](const CcdTrack& nt) { return nt.index0.value_or(*nt.index1); };
        const std::int64_t end = i + 1 < tracks.size() ? next_start(tracks[i + 1]) : total;
        if (!tracks[i].index1 || *t.index1 < 0 || *t.index1 >= end || end > total) {
            detail::fail(name, ": [TRACK ", t.number, "] INDEX 1=", *t.index1, " but its data ends at sector ", end,
                         " (image has ", total, " sectors)");
        }
        Track tr;
        tr.number = t.number;
        tr.mode = *t.mode == 0 ? TrackMode::Audio : *t.mode == 1 ? TrackMode::Mode1Raw : TrackMode::Mode2Raw;
        tr.start_lba = static_cast<std::uint32_t>(*t.index1);
        tr.length = static_cast<std::uint32_t>(end - *t.index1);
        tr.pregap = t.index0 && *t.index0 <= *t.index1 ? static_cast<std::uint32_t>(*t.index1 - *t.index0) : 0;
        tr.source = img;
        tr.file_offset = static_cast<std::uint64_t>(*t.index1) * kRawSectorSize;
        tr.sector_size = kRawSectorSize;
        out.push_back(std::move(tr));
    }
    return DiscImage(name, std::move(out));
}

// ---- dispatch ------------------------------------------------------------------------------------------------

DiscImage open_disc_image(const fs::path& path) {
    const std::string ext = lower(path.extension().string());
    if (ext == ".iso") {
        return read_iso(std::make_shared<FileSource>(path));
    }
    if (ext == ".cue" || ext == ".bin") {
        const fs::path cue = ext == ".cue" ? path : sibling(path, ".cue");
        return read_cue(read_text(cue), cue, file_opener());
    }
    if (ext == ".mds" || ext == ".mdf") {
        const FileSource mds(ext == ".mds" ? path : sibling(path, ".mds"));
        return read_mds(mds, std::make_shared<FileSource>(ext == ".mdf" ? path : sibling(path, ".mdf")));
    }
    if (ext == ".ccd" || ext == ".img") {
        const fs::path ccd = ext == ".ccd" ? path : sibling(path, ".ccd");
        return read_ccd(read_text(ccd), ccd.string(),
                        std::make_shared<FileSource>(ext == ".img" ? path : sibling(path, ".img")));
    }
    detail::fail(path.string(), ": unsupported image type '", path.extension().string(),
                 "' (expected .iso, .cue, .bin, .mds, .mdf, .ccd or .img)");
}

}  // namespace oa4::formats
