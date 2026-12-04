// asset info|export <file>: inspect and convert original image, palette and sound files (formats module).
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/lbm.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/formats/voc.hpp"
#include "oa4/formats/wav.hpp"

namespace {

using namespace oa4::formats;

constexpr std::string_view kUsage =
    "usage: asset info <file>\n"
    "       asset export <file> --out <file.png|file.wav> [--palette <file.PAL|file.COL> [--bank N]]\n"
    "  file types (extension + magic): .256, .LBM, .PAL, .COL, .VOC, .CD (speech, Creative Voice)\n";

enum class Kind { image256, lbm, pal, col, voc, unknown };

std::string lower_ext(const std::filesystem::path& p) {
    std::string e = p.extension().string();
    std::ranges::transform(e, e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return e;
}

const char* kind_name(Kind k) {
    switch (k) {
        case Kind::image256:
            return ".256 picture";
        case Kind::lbm:
            return "IFF picture (LBM)";
        case Kind::pal:
            return ".PAL palette (8-bit RGB)";
        case Kind::col:
            return ".COL palette banks (6-bit VGA)";
        case Kind::voc:
            return "Creative Voice sound";
        case Kind::unknown:
            break;
    }
    return "unknown";
}

Kind detect(const ByteSource& src, const std::string& ext) {
    std::array<std::uint8_t, 20> head{};
    const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(head.size(), src.size()));
    src.read(0, std::span<std::uint8_t>(head).first(n));
    const std::string_view magic(reinterpret_cast<const char*>(head.data()), n);
    if (magic.starts_with("Creative Voice File")) {
        return Kind::voc;
    }
    if (magic.starts_with("FORM")) {
        return Kind::lbm;
    }
    if (ext == ".256") {
        return Kind::image256;
    }
    if (ext == ".pal") {
        return Kind::pal;
    }
    if (ext == ".col") {
        return Kind::col;
    }
    return Kind::unknown;
}

void print_palette_range(const Palette& p) {
    oa4::cli::out(std::format("  colour 0 = #{:02x}{:02x}{:02x}, colour 255 = #{:02x}{:02x}{:02x}\n", p.colors[0].r,
                              p.colors[0].g, p.colors[0].b, p.colors[255].r, p.colors[255].g, p.colors[255].b));
}

int info(const ByteSource& src, Kind kind) {
    oa4::cli::out(std::format("{}\n  type: {}\n  size: {} bytes\n", src.name(), kind_name(kind), src.size()));
    switch (kind) {
        case Kind::image256: {
            const Image256 i = read_256(src);
            oa4::cli::out(std::format("  name: '{}'\n  flags: 0x{:04x}\n  dimensions: {} x {}\n  trailing bytes: {}\n",
                                      i.name, i.flags, i.image.width, i.image.height, i.trailing_bytes));
            break;
        }
        case Kind::lbm: {
            const Lbm l = read_lbm(src);
            oa4::cli::out(std::format(
                "  form: '{}'\n  dimensions: {} x {}\n  planes: {}\n  masking: {}\n  compression: {}\n  palette "
                "entries: {}\n",
                l.form_type, l.image.width, l.image.height, static_cast<int>(l.planes), static_cast<int>(l.masking),
                static_cast<int>(l.compression), l.palette_entries));
            break;
        }
        case Kind::pal:
            print_palette_range(read_pal(src));
            break;
        case Kind::col: {
            const ColBanks c = read_col(src);
            oa4::cli::out(std::format("  banks: {}\n", c.bank_count()));
            print_palette_range(c.bank(0));
            break;
        }
        case Kind::voc: {
            const Voc v = read_voc(src);
            std::map<int, int> types;
            for (const VocBlock& b : v.blocks) {
                ++types[b.type];
            }
            std::string list;
            for (const auto& [type, count] : types) {
                list += std::format(" {}x{}", count, type);
            }
            const double seconds = static_cast<double>(v.sound.samples.size()) / v.sound.channels / v.sound.sample_rate;
            oa4::cli::out(
                std::format("  version: {}.{}\n  blocks (count x type):{}\n  sample rate: {} Hz\n"
                            "  channels: {}\n  samples: {} ({:.2f} s)\n  text: '{}'\n",
                            v.version >> 8U, v.version & 0xFFU, list, v.sound.sample_rate, v.sound.channels,
                            v.sound.samples.size(), seconds, v.text));
            break;
        }
        case Kind::unknown:
            OA4_LOG_ERROR("cli", "asset info: '{}' is not a recognised asset type", src.name());
            return oa4::cli::kExitError;
    }
    return oa4::cli::kExitOk;
}

std::optional<Palette> load_palette(const std::string& path, std::size_t bank) {
    const FileSource src{std::filesystem::path(path)};
    const std::string ext = lower_ext(path);
    if (ext == ".pal") {
        return read_pal(src);
    }
    if (ext == ".col") {
        return read_col(src).bank(bank);
    }
    OA4_LOG_ERROR("cli", "asset export: palette '{}' must be a .PAL or .COL file", path);
    return std::nullopt;
}

int export_asset(const ByteSource& src, Kind kind, const oa4::cli::ParsedArgs& args) {
    const auto out = args.value("--out");
    if (!out) {
        OA4_LOG_ERROR("cli", "asset export: --out is required");
        return oa4::cli::kExitUsage;
    }
    const std::string out_ext = lower_ext(*out);
    const std::filesystem::path out_path(*out);
    if (out_path.has_parent_path()) {
        std::filesystem::create_directories(out_path.parent_path());
    }
    std::size_t bank = 0;
    if (const auto b = args.value("--bank")) {
        try {
            bank = std::stoul(*b);
        } catch (const std::exception&) {
            OA4_LOG_ERROR("cli", "asset export: --bank '{}' is not a number", *b);
            return oa4::cli::kExitUsage;
        }
    }
    std::optional<Palette> palette;
    if (const auto p = args.value("--palette")) {
        palette = load_palette(*p, bank);
        if (!palette) {
            return oa4::cli::kExitUsage;
        }
    }
    const auto expect_ext = [&](const char* want) {
        if (out_ext != want) {
            OA4_LOG_ERROR("cli", "asset export: a {} needs --out <file{}>, got '{}'", kind_name(kind), want, *out);
            return false;
        }
        return true;
    };
    switch (kind) {
        case Kind::image256: {
            if (!expect_ext(".png")) {
                return oa4::cli::kExitUsage;
            }
            if (!palette) {
                OA4_LOG_WARN("cli", "{}: no --palette given, using a greyscale ramp (colours are wrong)", src.name());
                palette = greyscale_palette();
            }
            write_png_indexed(out_path, read_256(src).image, *palette);
            break;
        }
        case Kind::lbm: {
            if (!expect_ext(".png")) {
                return oa4::cli::kExitUsage;
            }
            const Lbm l = read_lbm(src);
            write_png_indexed(out_path, l.image, palette.value_or(l.palette));
            break;
        }
        case Kind::pal:
        case Kind::col: {
            if (!expect_ext(".png")) {
                return oa4::cli::kExitUsage;
            }
            // 16x16 swatches of 8x8 pixels; colour i sits at row i/16, column i%16.
            const Palette p = kind == Kind::pal ? read_pal(src) : read_col(src).bank(bank);
            IndexedImage img{128, 128, std::vector<std::uint8_t>(128 * 128)};
            for (std::uint32_t y = 0; y < 128; ++y) {
                for (std::uint32_t x = 0; x < 128; ++x) {
                    img.pixels[y * 128 + x] = static_cast<std::uint8_t>((y / 8) * 16 + x / 8);
                }
            }
            write_png_indexed(out_path, img, p);
            break;
        }
        case Kind::voc:
            if (!expect_ext(".wav")) {
                return oa4::cli::kExitUsage;
            }
            write_wav(out_path, read_voc(src).sound);
            break;
        case Kind::unknown:
            OA4_LOG_ERROR("cli", "asset export: '{}' is not a recognised asset type", src.name());
            return oa4::cli::kExitError;
    }
    OA4_LOG_INFO("cli", "wrote {}", *out);
    return oa4::cli::kExitOk;
}

int run(const oa4::cli::Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 3> kValues{"--out", "--palette", "--bank"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, {}, error);
    if (!args || args->positional.size() != 2) {
        OA4_LOG_ERROR("cli", "asset: {}", error.empty() ? "expected an action and a file" : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    const std::string& action = args->positional[0];
    const std::string& file = args->positional[1];
    OA4_LOG_SCOPE("AssetCommand", "action={} file={}", action, file);
    if (action != "info" && action != "export") {
        OA4_LOG_ERROR("cli", "asset: unknown action '{}'", action);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    try {
        const FileSource src{std::filesystem::path(file)};
        const Kind kind = detect(src, lower_ext(file));
        return action == "info" ? info(src, kind) : export_asset(src, kind, *args);
    } catch (const FormatError& e) {
        OA4_LOG_ERROR("cli", "asset {}: {}", action, e.what());
        return oa4::cli::kExitError;
    }
}

const oa4::cli::Registration kRegistration{{.name = "asset",
                                            .arguments = "info|export <file> [--out <png|wav>] [--palette <file>]",
                                            .summary = "inspect or convert original images, palettes and sounds",
                                            .run = &run}};

}  // namespace
