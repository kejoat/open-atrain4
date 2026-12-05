#pragma once
// BMP export (the BMP buttons of the right panel and the line map, docs/spec/ui.md 8.1): window 29 NAME / BESTAETIGEN /
// ABBRECHEN asks for the file name, then `write` saves the picture; a failure shows the banner 92 (".BMP FILE WRITE
// ERROR!"). The caller (package G11) states what to write and opens the registered window "bmp_export":
//
//     request_bmp_export({.name = "A4", .write = [&](const std::string& name) { return save(name + ".BMP"); }});
//     ctx.open_window("bmp_export");
#include <functional>
#include <string>

namespace oa4::app {

struct BmpExportRequest {
    std::string name{};  // proposed file name without the extension (game encoding, at most 8 characters)
    std::function<bool(const std::string& name)> write{};  // false = the file could not be written
};

void request_bmp_export(BmpExportRequest request);

}  // namespace oa4::app
