#include "oa4/content/edition.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

#include "builtin_manifests.hpp"
#include "oa4/core/log.hpp"

namespace oa4::content {

bool is_user_data(const ManifestFile& f) noexcept {
    const std::string_view path = f.path;
    const std::string_view name =
        path.substr(path.find_last_of('/') == std::string_view::npos ? 0 : path.find_last_of('/') + 1);
    constexpr std::string_view kSettings = "DIP.DAT";
    return name.size() == kSettings.size() &&
           std::equal(name.begin(), name.end(), kSettings.begin(), [](char a, char b) {
               return (a >= 'a' && a <= 'z' ? static_cast<char>(a - 'a' + 'A') : a) == b;
           });
}

namespace {

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t pos = 0;
    while (true) {
        const std::size_t tab = line.find('\t', pos);
        out.push_back(line.substr(pos, tab == std::string_view::npos ? std::string_view::npos : tab - pos));
        if (tab == std::string_view::npos) {
            return out;
        }
        pos = tab + 1;
    }
}

template <class T>
std::optional<T> parse_number(std::string_view text) {
    T value{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

bool is_sha256(std::string_view text) {
    return text.size() == 64 &&
           std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool is_edition_id(std::string_view id) {
    return !id.empty() &&
           std::ranges::all_of(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

// Builds "origin:line: message" errors.
class LineError {
public:
    explicit LineError(std::string_view origin) : origin_(origin) {}
    void at(std::size_t line) { line_ = line; }
    template <class... Parts>
    [[noreturn]] void fail(const Parts&... parts) const {
        std::ostringstream os;
        os << origin_ << ":" << line_ << ": ";
        (os << ... << parts);
        throw ContentError(os.str());
    }

private:
    std::string_view origin_;
    std::size_t line_ = 0;
};

}  // namespace

std::string_view to_string(FileKind kind) noexcept {
    switch (kind) {
        case FileKind::game:
            return "game";
        case FileKind::map:
            return "map";
        case FileKind::media:
            return "media";
        case FileKind::extra:
            return "extra";
    }
    return "?";
}

std::optional<FileKind> parse_file_kind(std::string_view text) noexcept {
    for (const FileKind k : {FileKind::game, FileKind::map, FileKind::media, FileKind::extra}) {
        if (to_string(k) == text) {
            return k;
        }
    }
    return std::nullopt;
}

const ManifestFile* Edition::find_file(std::string_view path) const noexcept {
    const auto it = std::ranges::lower_bound(files, path, {}, &ManifestFile::path);
    return it != files.end() && it->path == path ? &*it : nullptr;
}

std::string normalize_path(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (const char c : path) {
        if (c == '/' || c == '\\') {
            if (!out.empty() && out.back() != '/') {
                out.push_back('/');
            }
        } else if (c >= 'a' && c <= 'z') {
            out.push_back(static_cast<char>(c - 'a' + 'A'));
        } else {
            out.push_back(c);
        }
    }
    if (!out.empty() && out.back() == '/') {
        out.pop_back();
    }
    return out;
}

Edition parse_manifest(std::string_view text, std::string_view origin) {
    Edition ed;
    LineError err(origin);
    bool have_format = false;
    std::size_t line_no = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        ++line_no;
        err.at(line_no);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto f = split_tabs(line);
        const std::string_view key = f[0];
        const auto need = [&](std::size_t n) {
            if (f.size() != n) {
                err.fail("'", key, "' needs ", n - 1, " tab-separated value(s), found ", f.size() - 1);
            }
        };
        if (key == "format") {
            need(2);
            if (f[1] != "1") {
                err.fail("unsupported manifest format '", f[1], "' (this build reads format 1)");
            }
            have_format = true;
        } else if (key == "id") {
            need(2);
            if (!is_edition_id(f[1])) {
                err.fail("edition id '", f[1], "' must be lower-case letters, digits and '-'");
            }
            ed.id = f[1];
        } else if (key == "name") {
            need(2);
            ed.name = f[1];
        } else if (key == "language") {
            need(2);
            ed.language = f[1];
        } else if (key == "medium") {
            need(2);
            if (f[1] != "cd" && f[1] != "floppy") {
                err.fail("medium '", f[1], "' must be 'cd' or 'floppy'");
            }
            ed.medium = f[1];
        } else if (key == "priority") {
            need(2);
            const auto v = parse_number<int>(f[1]);
            if (!v) {
                err.fail("priority '", f[1], "' is not a number");
            }
            ed.priority = *v;
        } else if (key == "status") {
            need(2);
            if (f[1] != "full" && f[1] != "exe-only") {
                err.fail("status '", f[1], "' must be 'full' or 'exe-only'");
            }
            ed.exe_only = f[1] == "exe-only";
        } else if (key == "exe") {
            need(2);
            ed.exe_path = normalize_path(f[1]);
        } else if (key == "exe-size") {
            need(2);
            const auto v = parse_number<std::uint64_t>(f[1]);
            if (!v) {
                err.fail("exe-size '", f[1], "' is not a number");
            }
            ed.exe_size = *v;
        } else if (key == "exe-sha256") {
            need(2);
            if (!is_sha256(f[1])) {
                err.fail("exe-sha256 '", f[1], "' is not 64 lower-case hex digits");
            }
            ed.exe_sha256 = f[1];
        } else if (key == "install-prefix") {
            if (f.size() > 2) {
                err.fail("'install-prefix' takes at most one value");
            }
            const std::string p = f.size() == 2 ? normalize_path(f[1]) : std::string{};
            ed.install_prefix = p.empty() ? p : p + "/";
        } else if (key == "file") {
            need(5);
            const auto kind = parse_file_kind(f[1]);
            if (!kind) {
                err.fail("file kind '", f[1], "' must be game, map, media or extra");
            }
            const auto size = parse_number<std::uint64_t>(f[2]);
            if (!size) {
                err.fail("file size '", f[2], "' is not a number");
            }
            if (!is_sha256(f[3])) {
                err.fail("file sha256 '", f[3], "' is not 64 lower-case hex digits");
            }
            const std::string path = normalize_path(f[4]);
            if (path.empty() || path != f[4]) {
                err.fail("file path '", f[4], "' is not normalized (expected '", path, "')");
            }
            ed.files.push_back({.path = path, .kind = *kind, .size = *size, .sha256 = std::string{f[3]}});
        } else if (key == "audio") {
            need(4);
            const auto number = parse_number<int>(f[1]);
            const auto sectors = parse_number<std::uint32_t>(f[2]);
            if (!number || *number < 1 || *number > 99 || !sectors) {
                err.fail("audio track '", f[1], "' / sectors '", f[2], "' invalid");
            }
            if (!is_sha256(f[3])) {
                err.fail("audio sha256 '", f[3], "' is not 64 lower-case hex digits");
            }
            ed.audio.push_back({.number = *number, .sectors = *sectors, .pcm_sha256 = std::string{f[3]}});
        } else {
            err.fail("unknown key '", key, "'");
        }
    }
    err.at(line_no);
    if (!have_format) {
        err.fail("missing 'format' line");
    }
    if (ed.id.empty() || ed.name.empty() || ed.language.empty() || ed.medium.empty() || ed.exe_path.empty() ||
        ed.exe_sha256.empty() || ed.exe_size == 0) {
        err.fail("edition '", ed.id, "' lacks one of id, name, language, medium, exe, exe-size, exe-sha256");
    }
    std::ranges::sort(ed.files, {}, &ManifestFile::path);
    if (const auto dup = std::ranges::adjacent_find(ed.files, {}, &ManifestFile::path); dup != ed.files.end()) {
        err.fail("file '", dup->path, "' is listed twice");
    }
    std::ranges::sort(ed.audio, {}, &AudioTrack::number);
    if (const auto dup = std::ranges::adjacent_find(ed.audio, {}, &AudioTrack::number); dup != ed.audio.end()) {
        err.fail("audio track ", dup->number, " is listed twice");
    }
    if (ed.exe_only != ed.files.empty()) {
        err.fail("edition '", ed.id, "': status ", ed.exe_only ? "exe-only" : "full", " but ", ed.files.size(),
                 " file lines");
    }
    if (!ed.exe_only) {
        const ManifestFile* exe = ed.find_file(ed.exe_path);
        if (exe == nullptr) {
            err.fail("exe '", ed.exe_path, "' is not in the file list");
        }
        if (exe->size != ed.exe_size || exe->sha256 != ed.exe_sha256) {
            err.fail("exe-size/exe-sha256 (", ed.exe_size, ", ", ed.exe_sha256, ") differ from the file line (",
                     exe->size, ", ", exe->sha256, ")");
        }
    }
    if (!ed.install_prefix.empty() && !ed.exe_path.starts_with(ed.install_prefix)) {
        err.fail("exe '", ed.exe_path, "' lies outside install-prefix '", ed.install_prefix, "'");
    }
    return ed;
}

std::string format_manifest(const Edition& ed) {
    std::ostringstream os;
    os << "# OpenA4 edition manifest (docs/installer.md): file names, sizes and SHA-256 only, no game data.\n"
       << "format\t1\n"
       << "id\t" << ed.id << "\n"
       << "name\t" << ed.name << "\n"
       << "language\t" << ed.language << "\n"
       << "medium\t" << ed.medium << "\n"
       << "priority\t" << ed.priority << "\n"
       << "status\t" << (ed.exe_only ? "exe-only" : "full") << "\n"
       << "exe\t" << ed.exe_path << "\n"
       << "exe-size\t" << ed.exe_size << "\n"
       << "exe-sha256\t" << ed.exe_sha256 << "\n";
    if (ed.install_prefix.empty()) {
        os << "install-prefix\n";
    } else {
        os << "install-prefix\t" << ed.install_prefix << "\n";
    }
    if (!ed.audio.empty()) {
        os << "# audio\t<track>\t<sectors>\t<pcm sha256>\n";
    }
    for (const AudioTrack& a : ed.audio) {
        os << "audio\t" << a.number << "\t" << a.sectors << "\t" << a.pcm_sha256 << "\n";
    }
    if (!ed.files.empty()) {
        os << "# file\t<kind>\t<size>\t<sha256>\t<path>\n";
    }
    for (const ManifestFile& f : ed.files) {
        os << "file\t" << to_string(f.kind) << "\t" << f.size << "\t" << f.sha256 << "\t" << f.path << "\n";
    }
    return os.str();
}

void EditionDb::add(Edition edition) {
    OA4_LOG_DEBUG("content", "edition {} ({}): {} files, {} audio tracks, priority {}", edition.id, edition.name,
                  edition.files.size(), edition.audio.size(), edition.priority);
    std::erase_if(editions_, [&](const Edition& e) { return e.id == edition.id; });
    editions_.push_back(std::move(edition));
    std::ranges::sort(editions_, [](const Edition& a, const Edition& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
    });
}

void EditionDb::load_dir(const std::filesystem::path& dir) {
    OA4_LOG_SCOPE("LoadEditionDir", "dir={}", log::path_str(dir));
    std::error_code ec;
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".tsv") {
            paths.push_back(entry.path());
        }
    }
    if (ec) {
        throw ContentError("cannot list edition folder '" + log::path_str(dir) + "': " + ec.message());
    }
    std::ranges::sort(paths);
    for (const auto& p : paths) {
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            throw ContentError("cannot open edition manifest '" + log::path_str(p) + "'");
        }
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        add(parse_manifest(text, log::path_str(p)));
    }
    OA4_LOG_INFO("content", "loaded {} edition manifest(s) from {}", paths.size(), log::path_str(dir));
}

const Edition* EditionDb::find(std::string_view id) const noexcept {
    const auto it = std::ranges::find(editions_, id, &Edition::id);
    return it == editions_.end() ? nullptr : &*it;
}

std::vector<const Edition*> EditionDb::find_by_exe(std::uint64_t size, std::string_view sha256) const {
    std::vector<const Edition*> out;
    for (const Edition& e : editions_) {
        if (e.exe_size == size && e.exe_sha256 == sha256) {
            out.push_back(&e);
        }
    }
    return out;
}

EditionDb EditionDb::builtin() {
    EditionDb db;
    for (const detail::BuiltinManifest& m : detail::builtin_manifests()) {
        if (m.name.empty()) {  // placeholder entry when data/editions/ is empty
            continue;
        }
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): embedded bytes are UTF-8 text
        const std::string_view text(reinterpret_cast<const char*>(m.text.data()), m.text.size());
        db.add(parse_manifest(text, std::string{"builtin:"} + std::string{m.name}));
    }
    return db;
}

}  // namespace oa4::content
