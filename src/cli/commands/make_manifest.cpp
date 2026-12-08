// make-manifest <source> [<disk image> ...] <edition-id> ...: writes an edition manifest (names, sizes, SHA-256) from
// an own copy. Used by developers to fill data/editions/; see docs/installer.md.
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/content/source.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/disc_image.hpp"

namespace {

using oa4::content::FileKind;

constexpr std::string_view kUsage =
    "usage: make-manifest <source> <edition-id> --name <text> --language <xx> [--medium cd|floppy]\n"
    "                     [--priority <n>] [--install-prefix <dir>] [--exe <path>] [--out <file>]\n";

// MAP01..MAP99 as the first path component.
bool is_map_folder(std::string_view path) {
    return path.size() > 6 && path.starts_with("MAP") && std::isdigit(static_cast<unsigned char>(path[3])) != 0 &&
           std::isdigit(static_cast<unsigned char>(path[4])) != 0 && path[5] == '/';
}

// The floppy installer's own files (docs/spec/formats/pak.md); the game is in its archives.
bool is_floppy_installer(std::string_view name) {
    return name == "DINSTALL.EXE" || name == "UNPAK.EXE" || name == "INSTALL.BAT" || name == "PAKINST.BAT" ||
           name == "VER" || name.ends_with(".PIF") || name.ends_with(".ICO");
}

// Not needed by the remake (identification only): Windows version, demos of other games, installer, readme files.
bool is_extra(std::string_view path) {
    const std::string_view name = path.substr(path.rfind('/') + 1);
    return path.starts_with("DEMO/") || path.starts_with("VFW/") || path.ends_with(".AVI") || path.ends_with(".WRI") ||
           name == "INSTALL.EXE" || name == "INSTALL.OPT" || name == "WINSTALL.EXE" || name == "HD_PRE_I.PCX" ||
           is_floppy_installer(name) || name.starts_with("README") || name.starts_with("LIESMICH") ||
           name.starts_with("LISEZMOI");
}

// Kind rules (docs/installer.md): map folders, the install folder (or everything on a floppy edition), known extras,
// then the rest of a CD (media the DOS game or its launcher reads from the CD).
FileKind classify(std::string_view path, std::string_view install_prefix, bool cd) {
    if (is_map_folder(path)) {
        return FileKind::map;
    }
    if (!cd && is_extra(path)) {
        return FileKind::extra;  // a floppy installer's own files and readme (the game comes out of its archives)
    }
    if (!install_prefix.empty() ? path.starts_with(install_prefix) : !cd) {
        return FileKind::game;
    }
    return is_extra(path) ? FileKind::extra : FileKind::media;
}

int run(const oa4::cli::Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 7> kValues{"--name",           "--language", "--medium", "--priority",
                                                      "--install-prefix", "--exe",      "--out"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, {}, error);
    if (!args || args->positional.size() < 2 || !args->value("--name") || !args->value("--language")) {
        OA4_LOG_ERROR("cli", "make-manifest: {}", error.empty() ? "missing arguments" : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    const std::string& id = args->positional.back();
    OA4_LOG_SCOPE("MakeManifest", "source={} id={}", args->positional[0], id);
    std::unique_ptr<oa4::content::Source> source;
    if (args->positional.size() == 2) {
        source = oa4::content::open_source(std::filesystem::path(args->positional[0]));
    } else {
        // Several sources: the disk images of one floppy edition.
        std::vector<std::filesystem::path> disks;
        for (std::size_t i = 0; i + 1 < args->positional.size(); ++i) {
            disks.emplace_back(args->positional[i]);
            if (!oa4::content::is_floppy_image_path(disks.back())) {
                OA4_LOG_ERROR("cli", "make-manifest: several sources must all be floppy disk images; '{}' is not",
                              args->positional[i]);
                return oa4::cli::kExitUsage;
            }
        }
        source = oa4::content::open_floppy_source(disks);
    }

    oa4::content::Edition ed;
    ed.id = id;
    ed.name = args->value("--name").value_or("");
    ed.language = args->value("--language").value_or("");
    ed.medium = args->value("--medium").value_or(source->disc() != nullptr ? "cd" : "floppy");
    ed.priority = std::stoi(args->value("--priority").value_or("100"));
    if (const auto prefix = args->value("--install-prefix")) {
        const std::string p = oa4::content::normalize_path(*prefix);
        ed.install_prefix = p.empty() ? p : p + "/";
    } else if (source->find("HD/_.EXE") != nullptr) {
        ed.install_prefix = "HD/";  // CD layout of the original: the installer copies \HD
    }
    ed.exe_path = oa4::content::normalize_path(args->value("--exe").value_or(ed.install_prefix + "_.EXE"));
    if (source->find(ed.exe_path) == nullptr) {
        OA4_LOG_ERROR("cli", "make-manifest: EXE '{}' not found in {} (use --exe)", ed.exe_path, source->name());
        return oa4::cli::kExitSource;
    }

    std::uint64_t total = 0;
    for (const auto& f : source->files()) {
        const FileKind kind = classify(f.path, ed.install_prefix, ed.is_cd());
        ed.files.push_back({.path = f.path, .kind = kind, .size = f.size, .sha256 = source->sha256(f)});
        total += f.size;
        OA4_LOG_DEBUG("cli", "{} {} {} {}", to_string(kind), f.size, ed.files.back().sha256, f.path);
    }
    const auto* exe = ed.find_file(ed.exe_path);
    ed.exe_size = exe->size;
    ed.exe_sha256 = exe->sha256;
    if (const oa4::formats::DiscImage* disc = source->disc()) {
        for (const auto& t : disc->tracks()) {
            if (!t.is_audio()) {
                continue;
            }
            oa4::Sha256 h;
            for (std::uint32_t first = 0; first < t.length;) {
                const std::uint32_t n = std::min<std::uint32_t>(446, t.length - first);
                h.update(disc->read_audio(t.number, first, n));
                first += n;
            }
            ed.audio.push_back({.number = t.number, .sectors = t.length, .pcm_sha256 = oa4::to_hex(h.finish())});
        }
    }
    const std::string text = oa4::content::format_manifest(ed);
    static_cast<void>(oa4::content::parse_manifest(text, "generated manifest"));  // self-check of the writer
    OA4_LOG_INFO("cli", "manifest {}: {} files ({} bytes), {} audio tracks, exe {} {}", ed.id, ed.files.size(), total,
                 ed.audio.size(), ed.exe_size, ed.exe_sha256);
    if (const auto out_file = args->value("--out")) {
        std::ofstream out(std::filesystem::path(*out_file), std::ios::binary);
        out << text;
        if (!out) {
            OA4_LOG_ERROR("cli", "make-manifest: cannot write '{}'", *out_file);
            return oa4::cli::kExitError;
        }
    } else {
        oa4::cli::out(text);
    }
    return oa4::cli::kExitOk;
}

const oa4::cli::Registration kRegistration{{.name = "make-manifest",
                                            .arguments = "<source> <edition-id> --name <text> --language <xx> [...]",
                                            .summary = "write an edition manifest (file names, sizes, SHA-256)",
                                            .run = &run}};

}  // namespace
