#include "oa4/mods/zip_reader.hpp"

#include <zip.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <map>
#include <set>
#include <system_error>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::mods {
namespace {

constexpr std::size_t kChunk = 64 * 1024;
constexpr std::size_t kMaxPathLength = 255;
constexpr std::uint32_t kUnixTypeMask = 0170000;
constexpr std::uint32_t kUnixSymlink = 0120000;
constexpr std::uint32_t kUnixRegular = 0100000;
constexpr std::uint32_t kUnixDirectory = 0040000;

char ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

char ascii_upper(char c) {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

std::string to_lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), ascii_lower);
    return out;
}

std::string to_upper(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), ascii_upper);
    return out;
}

bool is_device_name(std::string_view component) {
    const std::string stem = to_upper(component.substr(0, component.find('.')));
    // CONIN$ and CONOUT$ open the console like CON (security re-review I4).
    static constexpr std::array<std::string_view, 6> kPlain{"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    if (std::ranges::find(kPlain, stem) != kPlain.end()) {
        return true;
    }
    return stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '1' && stem[3] <= '9';
}

std::string ratio_text(std::uint64_t size, std::uint64_t compressed) {
    if (compressed == 0) {
        return "infinite";
    }
    return std::format("{}:1", size / compressed);
}

bool ratio_exceeds(std::uint64_t size, std::uint64_t compressed, std::uint64_t max_ratio) {
    return compressed == 0 ? size > 0 : size / compressed > max_ratio;
}

std::string libzip_error(zip_error_t& error) {
    std::string text = zip_error_strerror(&error);
    zip_error_fini(&error);
    return text;
}

}  // namespace

std::string printable_path(std::string_view path) {
    std::string out;
    for (const char c : path) {
        if (out.size() >= kMaxPathLength) {
            out += "...";
            break;
        }
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u >= 0x7f || c == '\\') {
            out += std::format("\\x{:02x}", u);
        } else {
            out += c;
        }
    }
    return out;
}

std::string printable_location(const std::filesystem::path& location) {
    const std::string text = log::path_str(location);
    const std::string name = log::path_str(location.filename());
    if (name.empty() || !text.ends_with(name)) {
        return printable_path(text);
    }
    return text.substr(0, text.size() - name.size()) + printable_path(name);  // the folder as written
}

std::string PackageError::to_string() const {
    return file.empty() ? message : std::format("{}: {}", file, message);
}

std::optional<std::string> check_package_path(std::string_view path) {
    if (path.empty()) {
        return "empty path";
    }
    if (path.size() > kMaxPathLength) {
        return std::format("path is longer than {} characters ({})", kMaxPathLength, path.size());
    }
    if (path.front() == '/') {
        return "absolute path";
    }
    if (path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) != 0 && path[1] == ':') {
        return "drive letter in the path";
    }
    for (const char c : path) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '\\') {
            return "backslash in the path (zip paths use '/')";
        }
        if (u < 0x20 || u == 0x7f) {
            return std::format("control character 0x{:02x} in the path", u);
        }
        if (u >= 0x80) {
            return "non-ASCII character in the path";
        }
        if (std::string_view(":*?\"<>|").find(c) != std::string_view::npos) {
            return std::format("character '{}' is not allowed in paths", c);
        }
    }
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part.empty()) {
            return "empty path component ('//' or trailing '/')";
        }
        if (part == "..") {
            return "path traversal ('..' component)";
        }
        if (part == ".") {
            return "'.' path component";
        }
        if (part.back() == '.' || part.back() == ' ') {
            return std::format("path component '{}' ends with a dot or space", part);
        }
        if (is_device_name(part)) {
            return std::format("'{}' is a Windows device name", part);
        }
        start = end + 1;
    }
    return std::nullopt;
}

bool is_allowed_file_type(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.rfind('.');
    if (dot != std::string_view::npos) {
        static constexpr std::array<std::string_view, 8> kExtensions{"json", "lua", "png", "wav",
                                                                     "flac", "ogg", "txt", "md"};
        if (std::ranges::find(kExtensions, to_lower(name.substr(dot + 1))) != kExtensions.end()) {
            return true;
        }
    } else {
        static constexpr std::array<std::string_view, 6> kDocs{"LICENSE", "LICENCE", "COPYING",
                                                               "README",  "NOTICE",  "AUTHORS"};
        if (std::ranges::find(kDocs, to_upper(name)) != kDocs.end()) {
            return true;
        }
    }
    // File names of the original map folders (data/editions/*.tsv, kind "map").
    static constexpr std::array<std::string_view, 16> kMapFiles{
        "AP.DAT", "AS.DAT", "AT.DAT", "AV.DAT", "DB.DAT", "DC.DAT", "DR.DAT", "MA.DAT",
        "MB.DAT", "MH.DAT", "MR.DAT", "PB.DAT", "SB.DAT", "TV.DAT", "MAP",    "SAV"};
    return to_lower(path).starts_with("maps/") && std::ranges::find(kMapFiles, to_upper(name)) != kMapFiles.end();
}

void check_case_collisions(std::span<const std::string> paths, std::vector<PackageError>& errors) {
    std::map<std::string, std::string, std::less<>> seen;  // lower-case -> first spelling
    std::set<std::string, std::less<>> reported;
    for (const std::string& path : paths) {
        // The path itself and every parent folder it implies.
        std::size_t end = 0;
        while (end != std::string::npos) {
            end = path.find('/', end + 1);
            const std::string prefix = path.substr(0, end);
            const auto [it, inserted] = seen.emplace(to_lower(prefix), prefix);
            if (!inserted && it->second != prefix && reported.insert(prefix).second) {
                errors.push_back(
                    {.file = prefix,
                     .message = std::format("differs only in letter case from '{}' (case collision)", it->second)});
            }
        }
    }
}

void ZipArchive::Closer::operator()(::zip* archive) const noexcept {
    zip_discard(archive);  // read-only: never write anything back
}

ZipArchive::ZipArchive() noexcept = default;
ZipArchive::ZipArchive(ZipArchive&& other) noexcept = default;
ZipArchive& ZipArchive::operator=(ZipArchive&& other) noexcept = default;
ZipArchive::~ZipArchive() = default;

ZipArchive ZipArchive::open_file(const std::filesystem::path& path, const PackageLimits& limits,
                                 std::vector<PackageError>& errors) {
    OA4_LOG_SCOPE("ZipArchive::open_file", "file={}", log::path_str(path));
    std::error_code ec;
    const std::uint64_t file_size = std::filesystem::file_size(path, ec);
    if (ec) {
        errors.push_back({.file = {}, .message = std::format("cannot read the zip file: {}", ec.message())});
        return {};
    }
    zip_error_t error;
    zip_error_init(&error);
#ifdef _WIN32
    zip_source_t* source = zip_source_win32w_create(path.c_str(), 0, -1, &error);
#else
    zip_source_t* source = zip_source_file_create(path.c_str(), 0, -1, &error);
#endif
    if (source == nullptr) {
        errors.push_back({.file = {}, .message = std::format("cannot open the zip file: {}", libzip_error(error))});
        return {};
    }
    ::zip* archive = zip_open_from_source(source, ZIP_RDONLY | ZIP_CHECKCONS, &error);
    if (archive == nullptr) {
        zip_source_free(source);
        errors.push_back({.file = {}, .message = std::format("not a valid zip file: {}", libzip_error(error))});
        return {};
    }
    zip_error_fini(&error);
    return open_checked(archive, file_size, limits, errors);
}

ZipArchive ZipArchive::open_memory(std::span<const std::uint8_t> data, const PackageLimits& limits,
                                   std::vector<PackageError>& errors) {
    zip_error_t error;
    zip_error_init(&error);
    zip_source_t* source = zip_source_buffer_create(data.data(), data.size(), 0, &error);
    if (source == nullptr) {
        errors.push_back({.file = {}, .message = std::format("cannot open the zip data: {}", libzip_error(error))});
        return {};
    }
    ::zip* archive = zip_open_from_source(source, ZIP_RDONLY | ZIP_CHECKCONS, &error);
    if (archive == nullptr) {
        zip_source_free(source);
        errors.push_back({.file = {}, .message = std::format("not a valid zip file: {}", libzip_error(error))});
        return {};
    }
    zip_error_fini(&error);
    return open_checked(archive, data.size(), limits, errors);
}

ZipArchive ZipArchive::open_checked(::zip* archive, std::uint64_t archive_size, const PackageLimits& limits,
                                    std::vector<PackageError>& errors) {
    ZipArchive result;
    result.zip_.reset(archive);
    const std::size_t errors_before = errors.size();
    auto fail = [&](std::string file, std::string message) {
        errors.push_back({.file = std::move(file), .message = std::move(message)});
    };

    const zip_int64_t count = zip_get_num_entries(archive, 0);
    if (count < 0) {
        fail({}, "cannot read the zip directory");
        result.zip_.reset();
        return result;
    }
    if (static_cast<std::uint64_t>(count) > limits.max_entries) {
        // Checked before looking at any entry, so a directory with millions of entries costs nothing.
        fail({}, std::format("{} entries, more than the limit of {}", count, limits.max_entries));
        result.zip_.reset();
        return result;
    }

    std::vector<std::string> paths;
    std::set<std::string, std::less<>> exact;
    std::uint64_t total = 0;
    for (zip_int64_t i = 0; i < count; ++i) {
        const auto index = static_cast<zip_uint64_t>(i);
        zip_stat_t st;
        zip_stat_init(&st);
        if (zip_stat_index(archive, index, 0, &st) != 0 || (st.valid & ZIP_STAT_NAME) == 0 || st.name == nullptr) {
            fail(std::format("entry #{}", i), "cannot read the entry header");
            continue;
        }
        const std::string name = st.name;
        const std::string raw = printable_path(name);  // for messages only
        const bool directory = !name.empty() && name.back() == '/';
        const std::string path = directory ? name.substr(0, name.size() - 1) : name;
        if (auto why = check_package_path(path)) {
            fail(raw, *why);
            continue;
        }
        if (!exact.insert(path).second) {
            fail(raw, "duplicate entry");
            continue;
        }
        paths.push_back(path);

        zip_uint8_t opsys = 0;
        zip_uint32_t attributes = 0;
        if (zip_file_get_external_attributes(archive, index, 0, &opsys, &attributes) == 0 && opsys == ZIP_OPSYS_UNIX) {
            const std::uint32_t type = (attributes >> 16) & kUnixTypeMask;
            if (type == kUnixSymlink) {
                fail(raw, "symbolic link (not allowed in mod packages)");
                continue;
            }
            if (type != 0 && type != kUnixRegular && type != kUnixDirectory) {
                fail(raw, std::format("special file (Unix file type 0{:o}) is not allowed", type));
                continue;
            }
        }
        if ((st.valid & ZIP_STAT_ENCRYPTION_METHOD) != 0 && st.encryption_method != ZIP_EM_NONE) {
            fail(raw, "encrypted entries are not supported");
            continue;
        }
        if ((st.valid & ZIP_STAT_COMP_METHOD) != 0 && st.comp_method != ZIP_CM_STORE &&
            st.comp_method != ZIP_CM_DEFLATE) {
            fail(raw, std::format("compression method {} is not supported (only stored and deflate)", st.comp_method));
            continue;
        }
        if ((st.valid & ZIP_STAT_SIZE) == 0 || (st.valid & ZIP_STAT_COMP_SIZE) == 0) {
            fail(raw, "entry without size information");
            continue;
        }
        if (directory) {
            if (st.size != 0) {
                fail(raw, std::format("folder entry with {} bytes of data", st.size));
            }
            continue;
        }
        if (!is_allowed_file_type(path)) {
            fail(raw,
                 "file type not allowed (allowed: json lua png wav flac ogg txt md, LICENSE/README, and the "
                 "original map file names inside maps/)");
            continue;
        }
        if (st.size > limits.max_file_size) {
            fail(raw, std::format("uncompressed size {} bytes exceeds the per-file limit of {} bytes", st.size,
                                  limits.max_file_size));
            continue;
        }
        if (st.comp_method == ZIP_CM_STORE && st.comp_size != st.size) {
            fail(raw, std::format("stored entry declares {} bytes but {} compressed bytes", st.size, st.comp_size));
            continue;
        }
        if (st.size >= limits.ratio_min_size && ratio_exceeds(st.size, st.comp_size, limits.max_ratio)) {
            fail(raw, std::format("compression ratio {} ({} of {} bytes) exceeds the limit of {}:1 (zip bomb?)",
                                  ratio_text(st.size, st.comp_size), st.comp_size, st.size, limits.max_ratio));
            continue;
        }
        total += st.size;  // each size <= max_file_size and count <= max_entries: cannot overflow
        result.entries_.push_back({.name = path, .index = index, .size = st.size, .compressed_size = st.comp_size});
    }
    if (total > limits.max_total_size) {
        fail({}, std::format("total uncompressed size {} bytes exceeds the limit of {} bytes", total,
                             limits.max_total_size));
    }
    if (total >= limits.ratio_min_size && ratio_exceeds(total, archive_size, limits.max_ratio)) {
        fail({},
             std::format("overall compression ratio {} ({} bytes unpack to {}) exceeds the limit of {}:1 (zip bomb?)",
                         ratio_text(total, archive_size), archive_size, total, limits.max_ratio));
    }
    check_case_collisions(paths, errors);

    if (errors.size() != errors_before) {
        OA4_LOG_DEBUG("mods", "zip directory: {} problem(s), {} valid entries", errors.size() - errors_before,
                      result.entries_.size());
    }
    std::ranges::sort(result.entries_, {}, &ZipEntry::name);
    return result;
}

const ZipEntry* ZipArchive::find(std::string_view name) const noexcept {
    const auto it = std::ranges::lower_bound(entries_, name, std::less<>{}, &ZipEntry::name);
    return it != entries_.end() && it->name == name ? &*it : nullptr;
}

std::optional<std::string> ZipArchive::read(const ZipEntry& entry, const Sink& sink) const {
    if (!zip_) {
        return "the zip file is not open";
    }
    zip_file_t* file = zip_fopen_index(zip_.get(), entry.index, 0);
    if (file == nullptr) {
        return std::format("cannot open the entry: {}", zip_strerror(zip_.get()));
    }
    std::optional<std::string> error;
    std::vector<std::uint8_t> buffer(kChunk);
    std::uint64_t total = 0;
    for (;;) {
        const zip_int64_t n = zip_fread(file, buffer.data(), buffer.size());
        if (n < 0) {
            error = std::format("read error: {}", zip_file_strerror(file));
            break;
        }
        if (n == 0) {
            break;
        }
        total += static_cast<std::uint64_t>(n);
        if (total > entry.size) {
            error = std::format("unpacks to more than the declared {} bytes", entry.size);
            break;
        }
        sink(std::span<const std::uint8_t>(buffer.data(), static_cast<std::size_t>(n)));
    }
    zip_fclose(file);
    if (!error && total != entry.size) {
        error = std::format("unpacks to {} bytes, but declares {}", total, entry.size);
    }
    return error;
}

std::optional<std::string> ZipArchive::read_all(const ZipEntry& entry, std::vector<std::uint8_t>& out) const {
    out.clear();
    out.reserve(static_cast<std::size_t>(entry.size));
    return read(entry,
                [&out](std::span<const std::uint8_t> chunk) { out.insert(out.end(), chunk.begin(), chunk.end()); });
}

}  // namespace oa4::mods
