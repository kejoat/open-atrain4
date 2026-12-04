// image tracks|ls|cat <image> [path]: debug helper over the CD image readers (formats module).
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/disc_image.hpp"
#include "oa4/formats/iso9660.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

using oa4::formats::DiscImage;
using oa4::formats::Iso9660;
using oa4::formats::IsoEntry;

constexpr std::string_view kUsage =
    "usage: image tracks <image>\n"
    "       image ls <image> [path] [--recursive]\n"
    "       image cat <image> <path> [--out <file>]   (writes the file to stdout or <file>)\n";

std::string format_date(const oa4::formats::IsoDate& d) {
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}", d.year, d.month, d.day, d.hour, d.minute);
}

void list(const Iso9660& fs, const std::string& path, bool recursive) {
    for (const IsoEntry& e : fs.list(path)) {
        const std::string full = (path == "/" || path.empty() ? std::string{} : path + "/") + e.name;
        oa4::cli::out(std::format("{:>10}  {}  {}{}\n", e.is_directory ? std::string{"<dir>"} : std::to_string(e.size),
                                  format_date(e.date), full, e.is_directory ? "/" : ""));
        if (recursive && e.is_directory) {
            list(fs, full, true);
        }
    }
}

int tracks(const DiscImage& image) {
    oa4::cli::out(
        std::format("{}: {} tracks, {} sectors\n", image.name(), image.tracks().size(), image.total_sectors()));
    for (const auto& t : image.tracks()) {
        const double seconds = static_cast<double>(t.length) / oa4::formats::kSectorsPerSecond;
        oa4::cli::out(std::format(
            "  track {:2}  {:<11}  start {:>7}  length {:>7} ({:6.1f} s)  pregap {:>3}  stride {}\n", t.number,
            oa4::formats::to_string(t.mode), t.start_lba, t.length, seconds, t.pregap, t.sector_size));
    }
    return oa4::cli::kExitOk;
}

int cat(const Iso9660& fs, const std::string& path, const std::optional<std::string>& out_file) {
    const auto entry = fs.find(path);
    if (!entry || entry->is_directory) {
        OA4_LOG_ERROR("cli", "image cat: '{}' is not a file on the image", path);
        return oa4::cli::kExitError;
    }
    std::vector<std::uint8_t> buf(std::size_t{1} << 20U);
    std::ofstream file;
    std::FILE* stream = stdout;
    if (out_file) {
        file.open(std::filesystem::path(*out_file), std::ios::binary);
        if (!file) {
            OA4_LOG_ERROR("cli", "image cat: cannot create '{}'", *out_file);
            return oa4::cli::kExitError;
        }
    } else {
#ifdef _WIN32
        static_cast<void>(_setmode(_fileno(stdout), _O_BINARY));  // no CRLF translation of binary data
#endif
    }
    for (std::uint64_t done = 0; done < entry->size;) {
        const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), entry->size - done));
        const std::span<std::uint8_t> part(buf.data(), n);
        fs.read_file_range(*entry, done, part);
        if (file.is_open()) {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes chars
            file.write(reinterpret_cast<const char*>(part.data()), static_cast<std::streamsize>(n));
        } else if (std::fwrite(part.data(), 1, n, stream) != n) {
            OA4_LOG_ERROR("cli", "image cat: writing to stdout failed after {} bytes", done);
            return oa4::cli::kExitError;
        }
        done += n;
    }
    if (file.is_open() && !file) {
        OA4_LOG_ERROR("cli", "image cat: writing '{}' failed", out_file.value_or(""));
        return oa4::cli::kExitError;
    }
    return oa4::cli::kExitOk;
}

int run(const oa4::cli::Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 1> kValues{"--out"};
    constexpr std::array<std::string_view, 1> kFlags{"--recursive"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() < 2) {
        OA4_LOG_ERROR("cli", "image: {}", error.empty() ? "missing arguments" : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    const std::string& action = args->positional[0];
    OA4_LOG_SCOPE("ImageCommand", "action={} image={}", action, args->positional[1]);
    const DiscImage image = oa4::formats::open_disc_image(std::filesystem::path(args->positional[1]));
    if (action == "tracks") {
        return tracks(image);
    }
    if (action == "ls") {
        const Iso9660 fs = Iso9660::open(image);
        oa4::cli::out(std::format("volume '{}', {} sectors\n", fs.volume_id(), fs.volume_sectors()));
        list(fs, args->positional.size() > 2 ? args->positional[2] : std::string{"/"}, args->has("--recursive"));
        return oa4::cli::kExitOk;
    }
    if (action == "cat" && args->positional.size() > 2) {
        return cat(Iso9660::open(image), args->positional[2], args->value("--out"));
    }
    OA4_LOG_ERROR("cli", "image: unknown action '{}' or missing path", action);
    static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
    return oa4::cli::kExitUsage;
}

const oa4::cli::Registration kRegistration{{.name = "image",
                                            .arguments = "tracks|ls|cat <image> [path]",
                                            .summary = "list tracks or files of a CD image, or extract a file",
                                            .run = &run}};

}  // namespace
