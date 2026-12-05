// map render <folder> --exe <_.EXE> --out <file.png> [...]: the main map view of a map/save folder as the original
// draws it (docs/spec/formats/maps.md: full or half size, cut level, 180 degree view, mesh), written as a 640x480
// PNG (--scale k: 640k x 480k with the HD sprite art of --mods-dir, D6 (b)). With --from-snapshot the map layers,
// office tower and vehicle tables, camera and view variables come from a memory snapshot of the running original
// (local verification: compare the PNG with the raw DOSBox capture taken at the same moment).
#include <array>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::cli {
int run_map_render(const Context& ctx);
}  // namespace oa4::cli

namespace {

using oa4::formats::FormatError;

constexpr std::string_view kUsage =
    "usage: map render <folder> --exe <_.EXE> --out <file.png> [--game <dir>] [--view x,y] [--from-snapshot <dir>]\n"
    "                  [--palette <PLTn.COL>] [--bank n] [--cut D] [--zoom 1|2] [--rotate] [--mesh 0|4]\n"
    "                  [--trace <file.txt>] [--scale 1..4] [--mods-dir <dir> [--enable <id>]...]\n"
    "  --exe            the unpatched German CD _.EXE (tables of the map view)\n"
    "  --game           game folder with TILE.DAT, T01..T08.X32, MT.X32, TV.DAT, PLT1.COL (default: folder of --exe)\n"
    "  --view           top-left cell of the main map window (default 8,0, or the snapshot's camera)\n"
    "  --from-snapshot  memory snapshot folder (manifest.json, mem_00000.bin, mem_A0000.bin): take the runtime map\n"
    "                   layers (EMS page frame), MA/AT, camera, deepest level, zoom, 180 degree flag and view\n"
    "                   variables from it\n"
    "  --palette/--bank palette file and bank (default PLT1.COL bank 3 = daylight; with --from-snapshot the\n"
    "                   snapshot's current palette)\n"
    "  --cut, --level   deepest visible level D 0..15 (default 15 = no cut)\n"
    "  --zoom           1 = full size (default), 2 = half size (DISPLAY SET: WIDE)\n"
    "  --rotate         the 180 degree picture of the camera --view (the mirrored camera is computed and clamped\n"
    "                   like the game does)\n"
    "  --mesh           the mesh option DS:0x0EE2: 4 = grid lines (default), 0 = none\n"
    "  --trace          write every draw call as text (debugging, comparison with draw lists)\n"
    "  --scale          write the picture at 2..4 times the size; sprites with HD art of that scale in the mods are\n"
    "                   drawn from it (full size only), everything else is scaled up pixel by pixel (default 1)\n"
    "  --mods-dir       apply the sprite art (1x and HD, docs/modding/hd-art.md) of the mods in this folder\n"
    "  --enable         load only these mods, in this order (repeatable; default: every installed mod)\n";

std::optional<std::pair<int, int>> parse_pair(const std::string& text) {
    const std::size_t comma = text.find(',');
    if (comma == std::string::npos) {
        return std::nullopt;
    }
    int a = 0;
    int b = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto ra = std::from_chars(begin, begin + comma, a);
    const auto rb = std::from_chars(begin + comma + 1, end, b);
    if (ra.ec != std::errc{} || ra.ptr != begin + comma || rb.ec != std::errc{} || rb.ptr != end) {
        return std::nullopt;
    }
    return std::pair{a, b};
}

std::optional<int> parse_int(const std::string& text) {
    int v = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), v);
    if (r.ec != std::errc{} || r.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return v;
}

std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
    const oa4::formats::FileSource source(path);
    return source.read_vector(0, static_cast<std::size_t>(source.size()));
}

// Memory snapshot of the running original (local/snapshots/*): conventional memory 0..A0000 and the upper area
// A0000..10FFF0 (EMS page frame at E000).
class Snapshot {
public:
    explicit Snapshot(const std::filesystem::path& dir) : dir_(dir) {
        OA4_LOG_SCOPE("Snapshot", "dir={}", dir.string());
        low_ = read_all(dir / "mem_00000.bin");
        high_ = read_all(dir / "mem_A0000.bin");
        const std::vector<std::uint8_t> manifest = read_all(dir / "manifest.json");
        const std::string text(manifest.begin(), manifest.end());
        const std::string key = "\"dgroup_base\":";
        const std::size_t at = text.find(key);
        if (at == std::string::npos) {
            throw FormatError((dir / "manifest.json").string() + ": no \"dgroup_base\"");
        }
        std::size_t pos = at + key.size();
        while (pos < text.size() && text[pos] == ' ') {
            ++pos;
        }
        std::size_t len = 0;
        while (pos + len < text.size() && text[pos + len] >= '0' && text[pos + len] <= '9') {
            ++len;
        }
        const auto base = parse_int(text.substr(pos, len));
        if (!base || *base <= 0 || *base % 16 != 0) {
            throw FormatError((dir / "manifest.json").string() + ": bad dgroup_base '" + text.substr(pos, len) + "'");
        }
        dgroup_ = static_cast<std::size_t>(*base);
        // Runtime segment of a Ghidra segment (image loaded at 0x1000): DGROUP is image segment 0x6444 (DS offset +
        // 0x64440 = image offset), so load segment = DGROUP segment - 0x6444.
        load_seg_ = static_cast<std::size_t>(*base / 16) - 0x6444;
        OA4_LOG_INFO("cli", "snapshot {}: DGROUP at {:#x}, load segment {:#x}", dir.string(), dgroup_, load_seg_);
    }

    // Bytes at a linear address (conventional or upper memory).
    [[nodiscard]] std::vector<std::uint8_t> bytes(std::size_t linear, std::size_t count) const {
        const std::vector<std::uint8_t>& src = linear >= kHighBase ? high_ : low_;
        const std::size_t off = linear >= kHighBase ? linear - kHighBase : linear;
        if (off + count > src.size()) {
            throw FormatError(
                std::format("{}: address {:#x} + {} lies outside the snapshot", dir_.string(), linear, count));
        }
        return {src.begin() + static_cast<std::ptrdiff_t>(off), src.begin() + static_cast<std::ptrdiff_t>(off + count)};
    }
    [[nodiscard]] std::vector<std::uint8_t> ds_bytes(std::size_t offset, std::size_t count) const {
        return bytes(dgroup_ + offset, count);
    }
    [[nodiscard]] std::uint16_t ds_word(std::size_t offset) const {
        const auto b = bytes(dgroup_ + offset, 2);
        return static_cast<std::uint16_t>(b[0] | (b[1] << 8U));
    }
    // Linear address of a Ghidra segment:offset.
    [[nodiscard]] std::size_t ghidra(std::size_t seg, std::size_t off) const {
        return (seg - 0x1000 + load_seg_) * 16 + off;
    }

private:
    static constexpr std::size_t kHighBase = 0xA0000;
    std::filesystem::path dir_;
    std::vector<std::uint8_t> low_, high_;
    std::size_t dgroup_ = 0;
    std::size_t load_seg_ = 0;
};

std::size_t count_differences(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
        n += a[i] != b[i] ? 1U : 0U;
    }
    return n;
}

// Replaces the layers with the snapshot's runtime copies (maps.md: MB at E000:0000, MR at E400:0000, MH at
// EC00:0000 in the EMS page frame; MA, DB, DR, AT in segment 5c31, saves.md 1) and takes the view variables.
oa4::world::MapData apply_snapshot(const oa4::world::MapData& map, const Snapshot& snap, oa4::render::MapViewport& view,
                                   oa4::render::MapViewState& state, bool keep_view) {
    // The view variables of window 0 (maps.md "The isometric view").
    oa4::world::MapFiles files = map.files();
    const auto replace = [&](std::vector<std::uint8_t>& layer, std::size_t linear, const char* name) {
        std::vector<std::uint8_t> runtime = snap.bytes(linear, layer.size());
        OA4_LOG_INFO("cli", "snapshot {}: {} bytes differ from the file", name, count_differences(layer, runtime));
        layer = std::move(runtime);
    };
    replace(files.mb, 0xE0000, "MB");
    replace(files.mr, 0xE4000, "MR");
    replace(files.mh, 0xEC000, "MH");
    replace(files.ma, snap.ghidra(0x5C31, 0x971C), "MA");
    // The catalogue changes while the game runs (saves.md 8), so it must come from the same moment.
    replace(files.db, snap.ghidra(0x5C31, 0x1D46), "DB");
    replace(files.dr, snap.ghidra(0x5C31, 0x4946), "DR");
    if (files.at.empty()) {
        files.at.resize(oa4::world::kVehicleSlots * oa4::world::kVehicleRecordSize);
    }
    replace(files.at, snap.ghidra(0x5C31, 0x8A18), "AT");
    if (!keep_view) {
        view.cell_x = static_cast<std::int16_t>(snap.ds_word(0x0E94));
        view.cell_y = static_cast<std::int16_t>(snap.ds_word(0x0E98));
    }
    view.deepest_level = static_cast<std::int16_t>(snap.ds_word(0x0ED4));
    const std::size_t origin_seg = snap.ds_word(0x6274);
    const auto origin = snap.bytes(origin_seg * 16 + 0xA0CA, 4);
    view.origin = {static_cast<std::int16_t>(origin[2] | (origin[3] << 8U)),
                   static_cast<std::int16_t>(origin[0] | (origin[1] << 8U))};
    state.mesh = snap.ds_word(0x0EE2);
    state.sprite_c7 = snap.ds_word(0x61B4);
    view.zoom = snap.ds_word(0x0ECA) == 2 ? 2 : 1;
    // DS:0x0ECE: the 180 degree window's value; the camera at DS:0x0E94 is the unrotated one.
    view.rotated = snap.ds_word(0x0ECE) != 0;
    return oa4::world::MapData::from_files(std::move(files), "snapshot");
}

// The mods of `mods_dir` (cosmetic layers, `enable` = load order, empty = every installed mod): their 1x sprite
// replacements go into `graphics`, their HD sprites at `scale` (D6 (b)) into the result. Rejections are logged.
oa4::render::HdSpriteSet apply_mod_sprites(const std::string& mods_dir, const std::vector<std::string>& enable,
                                           oa4::render::MapGraphics& graphics, const oa4::formats::Palette& reference,
                                           std::int32_t scale) {
    std::optional<std::vector<std::string>> enabled;
    if (!enable.empty()) {
        enabled = enable;
    }
    const oa4::mods::LoadedMods mods(std::filesystem::path(mods_dir), {.edition = {}, .enabled = enabled});
    oa4::content::Vfs vfs;
    mods.mount(vfs, oa4::content::kCosmeticContent);
    oa4::content::Replacements replacements(vfs);
    oa4::render::HdSpriteSet hd{.scale = scale, .sprites = {}, .reference = &reference};
    if (scale > 1) {
        hd.sprites.resize(graphics.sprites.size());
    }
    std::size_t hd_count = 0;
    for (std::size_t id = 0; id < graphics.sprites.size(); ++id) {
        oa4::formats::Sprite& sprite = graphics.sprites[id];
        std::size_t owner = 0;  // layer of the 1x art in use: lower HD art must not show over it
        if (auto r = replacements.sprite(id, sprite, reference)) {
            sprite.image = std::move(r->image);
            owner = r->source.layer_index;
        }
        if (scale > 1) {
            if (auto r = replacements.hd_sprite(id, sprite, reference, scale, owner)) {
                hd.sprites[id] = std::move(r->image);
                ++hd_count;
            }
        }
    }
    OA4_LOG_INFO("cli", "map render: mods of {}: {} sprite replacements, {} HD sprites at {}x, {} rejected", mods_dir,
                 replacements.used() - hd_count, hd_count, scale, replacements.rejections().size());
    return hd;
}

std::string describe(const oa4::render::MapDrawCall& c) {
    if (c.kind == oa4::render::MapDrawCall::Kind::sprite) {
        return std::format("S {} {} {} id={:#x} at={},{}{}\n", c.cell_x, c.cell_y, c.level, c.id, c.at.x, c.at.y,
                           c.mirrored ? " mirrored" : "");
    }
    return std::format("T {} {} {} at={},{} c={},{},{},{} p={},{},{},{},{}\n", c.cell_x, c.cell_y, c.level, c.at.x,
                       c.at.y, c.corners[0], c.corners[1], c.corners[2], c.corners[3], c.flags[0], c.flags[1],
                       c.flags[2], c.flags[3], c.flags[4]);
}

}  // namespace

namespace oa4::cli {

int run_map_render(const Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 15> kValues{
        "--exe", "--game", "--view", "--out",   "--from-snapshot", "--palette",  "--bank",  "--level",
        "--cut", "--zoom", "--mesh", "--trace", "--scale",         "--mods-dir", "--enable"};
    constexpr std::array<std::string_view, 2> kFlags{"--help", "--rotate"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    if (args && args->has("--help")) {
        out(kUsage);
        return kExitOk;
    }
    if (!args || args->positional.size() != 2 || !args->value("--exe") || !args->value("--out")) {
        OA4_LOG_ERROR("cli", "map render: {}",
                      error.empty() ? "expected: render <folder> --exe <_.EXE> --out <png>" : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return kExitUsage;
    }
    const std::filesystem::path folder(args->positional[1]);
    const std::filesystem::path exe(*args->value("--exe"));
    const std::filesystem::path game = args->value("--game").value_or(exe.parent_path().string());
    OA4_LOG_SCOPE("MapRender", "folder={} exe={} game={}", folder.string(), exe.string(), game.string());

    render::MapViewport view{.cell_x = 8, .cell_y = 0};
    render::MapViewState state;
    bool view_given = false;
    if (const auto text = args->value("--view")) {
        const auto cell = parse_pair(*text);
        if (!cell || cell->first < 0 || cell->first > 127 || cell->second < 0 || cell->second > 127) {
            OA4_LOG_ERROR("cli", "map render: --view expects x,y with 0..127 (got '{}')", *text);
            return kExitUsage;
        }
        view.cell_x = cell->first;
        view.cell_y = cell->second;
        view_given = true;
    }
    int bank = 3;
    if (const auto text = args->value("--bank")) {
        const auto v = parse_int(*text);
        if (!v || *v < 0 || *v > 7) {
            OA4_LOG_ERROR("cli", "map render: --bank expects 0..7 (got '{}')", *text);
            return kExitUsage;
        }
        bank = *v;
    }

    world::MapData map = world::MapData::load(folder);
    std::optional<formats::Palette> palette;
    if (const auto snap_dir = args->value("--from-snapshot")) {
        const Snapshot snap{std::filesystem::path(*snap_dir)};
        map = apply_snapshot(map, snap, view, state, view_given);
        if (!args->value("--palette") && !args->value("--bank")) {
            // The current palette DS:0x1F2A (palettes.md), so captures at any hour compare exactly.
            palette = formats::palette_from_vga_dac(snap.ds_bytes(0x1F2A, formats::Palette::kBytes),
                                                    *snap_dir + " DS:0x1F2A");
        }
    }
    for (const std::string_view name : {"--level", "--cut"}) {
        if (const auto text = args->value(name)) {
            const auto v = parse_int(*text);
            if (!v || *v < 0 || *v > 15) {
                OA4_LOG_ERROR("cli", "map render: {} expects 0..15 (got '{}')", name, *text);
                return kExitUsage;
            }
            view.deepest_level = *v;
        }
    }
    if (const auto text = args->value("--zoom")) {
        const auto v = parse_int(*text);
        if (!v || (*v != 1 && *v != 2)) {
            OA4_LOG_ERROR("cli", "map render: --zoom expects 1 or 2 (got '{}')", *text);
            return kExitUsage;
        }
        view.zoom = *v;
    }
    if (const auto text = args->value("--mesh")) {
        const auto v = parse_int(*text);
        if (!v || (*v != 0 && *v != 4)) {
            OA4_LOG_ERROR("cli", "map render: --mesh expects 0 or 4 (got '{}')", *text);
            return kExitUsage;
        }
        state.mesh = static_cast<std::uint16_t>(*v);
    }
    if (args->has("--rotate")) {
        view.rotated = true;
    }
    const int camera_x = view.cell_x;
    const int camera_y = view.cell_y;
    if (view.rotated) {
        // `1177:0ea6`: the picture is drawn with the mirrored camera, clamped like every camera change.
        const render::Camera mirrored =
            render::rotated_camera({.cell_x = view.cell_x, .cell_y = view.cell_y}, view.redraw, view.zoom,
                                   render::camera_limits(view.redraw, view.zoom));
        view.cell_x = mirrored.cell_x;
        view.cell_y = mirrored.cell_y;
    }

    std::int32_t scale = 1;
    if (const auto text = args->value("--scale")) {
        const auto v = parse_int(*text);
        if (!v || *v < 1 || *v > formats::kMaxArtScale) {
            OA4_LOG_ERROR("cli", "map render: --scale expects 1..{} (got '{}')", formats::kMaxArtScale, *text);
            return kExitUsage;
        }
        scale = *v;
    }

    render::MapGraphics graphics = render::MapGraphics::load(game);
    // Sprites are checked against and anchored to the daylight palette of season 0 (docs/modding/assets.md).
    const formats::Palette reference = formats::read_col(formats::FileSource(game / "PLT1.COL")).bank(3);
    render::HdSpriteSet hd_sprites{.scale = scale, .sprites = {}};
    if (const auto mods_dir = args->value("--mods-dir")) {
        hd_sprites = apply_mod_sprites(*mods_dir, args->all("--enable"), graphics, reference, scale);
    }
    render::MapRenderer renderer(graphics, world::read_exe_tables(formats::FileSource(exe)));
    std::vector<render::MapDrawCall> trace;
    if (args->value("--trace")) {
        renderer.set_trace(&trace);
    }
    render::Framebuffer8 canvas(render::kClassicSize);
    render::HdCanvas hd;
    if (scale > 1) {
        hd.reset({0, 0, canvas.width(), canvas.height()}, scale);
        renderer.set_hd(&hd, &hd_sprites);
    }
    renderer.draw(canvas, map, view, state);

    if (!palette) {
        const std::filesystem::path palette_path = args->value("--palette").value_or((game / "PLT1.COL").string());
        palette = formats::read_col(formats::FileSource(palette_path)).bank(static_cast<std::size_t>(bank));
    }
    const std::filesystem::path out_path(*args->value("--out"));
    if (scale > 1) {
        render::Rgba32Image rgba;
        render::to_rgba32(hd, *palette, reference, {}, rgba);
        formats::write_png_rgba(out_path, static_cast<std::uint32_t>(rgba.size.w),
                                static_cast<std::uint32_t>(rgba.size.h), rgba.bytes);
    } else {
        formats::IndexedImage image;
        image.width = static_cast<std::uint32_t>(canvas.width());
        image.height = static_cast<std::uint32_t>(canvas.height());
        image.pixels.assign(canvas.pixels().begin(), canvas.pixels().end());
        formats::write_png_rgba(out_path, image.width, image.height, formats::to_rgba(image, *palette));
    }
    if (const auto trace_path = args->value("--trace")) {
        std::string text;
        for (const render::MapDrawCall& c : trace) {
            text += describe(c);
        }
        const std::vector<std::uint8_t> bytes(text.begin(), text.end());
        formats::write_file(*trace_path, bytes);
    }
    out(std::format(
        "{}: camera ({}, {}), drawn top-left cell ({}, {}){}, origin ({}, {}), D {}, zoom {}, mesh {}, "
        "written {} ({} draw calls traced)\n",
        folder.string(), camera_x, camera_y, view.cell_x, view.cell_y, view.rotated ? " rotated" : "", view.origin.x,
        view.origin.y, view.deepest_level, view.zoom, state.mesh, out_path.string(), trace.size()));
    return kExitOk;
}

}  // namespace oa4::cli
