#include "oa4/world/memory_snapshot.hpp"

#include <charconv>
#include <format>
#include <system_error>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::world {
namespace {

using formats::FormatError;

constexpr std::size_t kHighBase = 0xA0000;       // mem_A0000.bin starts here
constexpr std::size_t kDgroupImageSeg = 0x6444;  // DGROUP's segment in the image (Ghidra: image at 0x1000)
constexpr std::size_t kLayerSegment = 0x5C31;    // segment of the layer pointers and tables (saves.md 1)

std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
    const formats::FileSource source(path);
    return source.read_vector(0, static_cast<std::size_t>(source.size()));
}

// The number after `"dgroup_base":` in manifest.json (snapshot.py writes it as a plain integer).
std::size_t parse_dgroup_base(const std::string& text, const std::filesystem::path& path) {
    const std::string key = "\"dgroup_base\":";
    const std::size_t at = text.find(key);
    if (at == std::string::npos) {
        throw FormatError(path.string() + ": no \"dgroup_base\"");
    }
    std::size_t pos = at + key.size();
    while (pos < text.size() && text[pos] == ' ') {
        ++pos;
    }
    std::size_t value = 0;
    const auto r = std::from_chars(text.data() + pos, text.data() + text.size(), value);
    if (r.ec != std::errc{} || value == 0 || value % 16 != 0) {
        throw FormatError(std::format("{}: bad dgroup_base '{}'", path.string(), text.substr(pos, 12)));
    }
    return value;
}

std::size_t count_differences(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
        n += a[i] != b[i] ? 1U : 0U;
    }
    return n;
}

}  // namespace

MemorySnapshot MemorySnapshot::load(const std::filesystem::path& dir) {
    OA4_LOG_SCOPE("MemorySnapshot::load", "dir={}", dir.string());
    std::vector<std::uint8_t> low = read_all(dir / "mem_00000.bin");
    std::vector<std::uint8_t> high = read_all(dir / "mem_A0000.bin");
    const std::vector<std::uint8_t> manifest = read_all(dir / "manifest.json");
    const std::size_t base = parse_dgroup_base(std::string(manifest.begin(), manifest.end()), dir / "manifest.json");
    return {std::move(low), std::move(high), base, dir.string()};
}

MemorySnapshot::MemorySnapshot(std::vector<std::uint8_t> low, std::vector<std::uint8_t> high, std::size_t dgroup_base,
                               std::string name)
    : low_(std::move(low)), high_(std::move(high)), dgroup_(dgroup_base), name_(std::move(name)) {
    if (dgroup_ % 16 != 0 || dgroup_ / 16 <= kDgroupImageSeg) {
        throw FormatError(std::format("{}: DGROUP base {:#x} is not a plausible paragraph", name_, dgroup_));
    }
    load_segment_ = dgroup_ / 16 - kDgroupImageSeg;
    OA4_LOG_INFO("world", "snapshot {}: DGROUP at {:#x}, load segment {:#x}", name_, dgroup_, load_segment_);
}

std::vector<std::uint8_t> MemorySnapshot::bytes(std::size_t linear, std::size_t count) const {
    const std::vector<std::uint8_t>& src = linear >= kHighBase ? high_ : low_;
    const std::size_t off = linear >= kHighBase ? linear - kHighBase : linear;
    if (off + count > src.size()) {
        throw FormatError(std::format("{}: address {:#x} + {} lies outside the snapshot", name_, linear, count));
    }
    return {src.begin() + static_cast<std::ptrdiff_t>(off), src.begin() + static_cast<std::ptrdiff_t>(off + count)};
}

std::vector<std::uint8_t> MemorySnapshot::ds_bytes(std::size_t offset, std::size_t count) const {
    return bytes(dgroup_ + offset, count);
}

std::uint16_t MemorySnapshot::ds_word(std::size_t offset) const {
    const auto b = ds_bytes(offset, 2);
    return static_cast<std::uint16_t>(b[0] | (b[1] << 8U));
}

std::size_t MemorySnapshot::ghidra(std::size_t segment, std::size_t offset) const {
    return (segment - 0x1000 + load_segment_) * 16 + offset;
}

std::size_t MemorySnapshot::far_pointer(std::size_t segment, std::size_t offset) const {
    const auto b = bytes(ghidra(segment, offset), 4);
    const std::size_t off = static_cast<std::size_t>(b[0]) | (static_cast<std::size_t>(b[1]) << 8U);
    const std::size_t seg = static_cast<std::size_t>(b[2]) | (static_cast<std::size_t>(b[3]) << 8U);
    return seg * 16 + off;
}

MapFiles snapshot_map_files(const MapFiles& files, const MemorySnapshot& snap, bool check,
                            std::vector<SnapshotLayerReport>* report) {
    OA4_LOG_SCOPE("snapshot_map_files", "snapshot={} check={}", snap.name(), check);
    MapFiles out = files;
    if (out.at.empty()) {
        out.at.resize(kVehicleSlots * kVehicleRecordSize);
    }
    struct Layer {
        std::string_view name;
        std::vector<std::uint8_t>* bytes;
        std::size_t linear;
        bool paged;  // lives in the EMS page frame
    };
    const Layer layers[] = {
        {"MB", &out.mb, snap.far_pointer(kLayerSegment, 0xD71C), true},
        {"MR", &out.mr, snap.far_pointer(kLayerSegment, 0x9718), true},
        {"MH", &out.mh, snap.far_pointer(kLayerSegment, 0xD720), true},
        {"MA", &out.ma, snap.ghidra(kLayerSegment, 0x971C), false},
        // The catalogue changes while the game runs (saves.md 8), so it must come from the same moment.
        {"DB", &out.db, snap.ghidra(kLayerSegment, 0x1D46), false},
        {"DR", &out.dr, snap.ghidra(kLayerSegment, 0x4946), false},
        {"AT", &out.at, snap.ghidra(kLayerSegment, 0x8A18), false},
    };
    for (const Layer& l : layers) {
        std::vector<std::uint8_t> runtime = snap.bytes(l.linear, l.bytes->size());
        const std::size_t differing = count_differences(*l.bytes, runtime);
        OA4_LOG_INFO("world", "snapshot {}: {} at {:#x}, {} of {} bytes differ from the file", snap.name(), l.name,
                     l.linear, differing, runtime.size());
        if (report != nullptr) {
            report->push_back({.layer = l.name, .differing = differing, .size = runtime.size()});
        }
        if (check && l.paged && differing * 2 > runtime.size()) {
            throw FormatError(std::format(
                "{}: {} at {:#x} differs from the map file in {} of {} bytes: the EMS page frame held other pages "
                "when the snapshot was taken (take it at the tick gate: tools/dosbox/tickgate.py stop, then "
                "snapshot.py save), or the snapshot belongs to another map",
                snap.name(), l.name, l.linear, differing, runtime.size()));
        }
        *l.bytes = std::move(runtime);
    }
    return out;
}

}  // namespace oa4::world
