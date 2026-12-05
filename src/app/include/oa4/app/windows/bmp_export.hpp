#pragma once
// BMP export (the BMP buttons of the right panel and the Spielinfo pages, docs/spec/ui.md 8.1, 17.4): window 29
// NAME / BESTAETIGEN / ABBRECHEN asks for the file name, then `write` saves the picture; a failure shows the banner 92
// (".BMP FILE WRITE ERROR!"). The caller states what to write and opens the registered window "bmp_export":
//
//     request_bmp_export({.name = "A4", .write = [&](const std::string& name) { return save(name + ".BMP"); }});
//     ctx.open_window("bmp_export");
//
// encode_bmp() builds the file the original writes (4ccc:0040) for a rectangle of the screen.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::app {

struct BmpExportRequest {
    std::string name{};  // proposed file name without the extension (game encoding, at most 8 characters)
    std::function<bool(const std::string& name)> write{};  // false = the file could not be written
    std::optional<render::Point> at{};  // top-left of window 29 (default: centred in the dialog area)
};

void request_bmp_export(BmpExportRequest request);

// The original's BMP (4ccc:0040): 14-byte file header (size = w*h + 0x436, data at 0x436), 40-byte info header
// (w, h, 1 plane, 8 bits, no compression, image size w*h, resolution and colour counts 0), 256 palette entries
// B, G, R, 0 with every 6-bit DAC value v written as v*4 + 2, then the rows bottom-up, w bytes each without padding.
// `palette` is the screen palette (8-bit, widened from 6 bits as formats::expand_6bit; other values are taken >> 2).
[[nodiscard]] std::vector<std::uint8_t> encode_bmp(const render::Framebuffer8& fb, const render::Rect& r,
                                                   const formats::Palette& palette);

// The name as the original writes it (4ccc:05fc): space, '.' and '/' become '@', at most 9 characters.
[[nodiscard]] std::string bmp_file_stem(std::string name);

// encode_bmp() into `file` (the folder is created); false with a WARN log when it cannot be written.
bool write_bmp(const std::filesystem::path& file, const render::Framebuffer8& fb, const render::Rect& r,
               const formats::Palette& palette);

}  // namespace oa4::app
