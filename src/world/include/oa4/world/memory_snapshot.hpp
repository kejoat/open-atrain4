#pragma once

// Memory snapshot of the running original (original/tools/dosbox/snapshot.py: manifest.json, mem_00000.bin,
// mem_A0000.bin) and the runtime map layers in it, for local comparisons with DOSBox captures (`openA4-cli map render
// --from-snapshot`). Addresses: docs/spec/formats/saves.md sections 1 and 3, maps.md "Sprite selection and camera".
//
//   const MemorySnapshot snap = MemorySnapshot::load("local/snapshots/x");
//   std::vector<SnapshotLayerReport> report;
//   MapFiles runtime = snapshot_map_files(map.files(), snap, true, &report);

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/world/map_data.hpp"

namespace oa4::world {

class MemorySnapshot {
public:
    // Reads a snapshot folder; throws formats::FormatError naming the file on missing or malformed data.
    static MemorySnapshot load(const std::filesystem::path& dir);
    // `low` = conventional memory from 0, `high` = memory from 0xA0000 (EMS page frame at 0xE0000), `dgroup_base` =
    // linear address of DS:0 (a multiple of 16); `name` appears in error messages.
    MemorySnapshot(std::vector<std::uint8_t> low, std::vector<std::uint8_t> high, std::size_t dgroup_base,
                   std::string name);

    // Bytes at a linear address; throws FormatError when they lie outside the snapshot.
    [[nodiscard]] std::vector<std::uint8_t> bytes(std::size_t linear, std::size_t count) const;
    [[nodiscard]] std::vector<std::uint8_t> ds_bytes(std::size_t offset, std::size_t count) const;
    [[nodiscard]] std::uint16_t ds_word(std::size_t offset) const;
    // Linear address of a Ghidra segment:offset (image loaded at segment 0x1000; DGROUP is image segment 0x6444).
    [[nodiscard]] std::size_t ghidra(std::size_t segment, std::size_t offset) const;
    // Linear address a far pointer (offset word, segment word) stored at Ghidra segment:offset points to.
    [[nodiscard]] std::size_t far_pointer(std::size_t segment, std::size_t offset) const;
    [[nodiscard]] std::size_t dgroup_base() const noexcept { return dgroup_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }

private:
    std::vector<std::uint8_t> low_, high_;
    std::size_t dgroup_ = 0;
    std::size_t load_segment_ = 0;
    std::string name_;
};

// How much of a runtime layer differs from the file it was loaded from.
struct SnapshotLayerReport {
    std::string_view layer;  // "MB", "MR", ...
    std::size_t differing = 0;
    std::size_t size = 0;
};

// The map files with the layers replaced by their runtime copies: MB, MR, MH through their far pointers
// (5c31:D71C, 5c31:9718, 5c31:D720; EMS page frame), MA, DB, DR and the vehicle table AT from segment 5c31. With
// `check`, a FormatError is thrown when MB, MR or MH differs from `files` in more than half of its bytes: at that
// moment the EMS page frame held other pages (a snapshot taken while the game was drawing or loading; snapshots at
// the tick gate are safe) or the snapshot belongs to another map. `report` (optional) gets one entry per layer.
MapFiles snapshot_map_files(const MapFiles& files, const MemorySnapshot& snap, bool check,
                            std::vector<SnapshotLayerReport>* report = nullptr);

}  // namespace oa4::world
