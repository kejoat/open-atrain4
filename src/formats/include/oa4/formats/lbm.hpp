#pragma once

#include <cstdint>
#include <string>

#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"

namespace oa4::formats {

// IFF picture: FORM ILBM (planar, up to 8 planes) or FORM PBM (chunky). Compression none or ByteRun1.
struct Lbm {
    std::string form_type;  // "ILBM" or "PBM "
    IndexedImage image;
    Palette palette;  // from CMAP (8-bit); entries beyond the CMAP stay black
    bool has_palette = false;
    std::uint32_t palette_entries = 0;
    std::uint8_t planes = 0;
    std::uint8_t masking = 0;      // 0 none, 1 mask plane (skipped), 2 transparent colour, 3 lasso
    std::uint8_t compression = 0;  // 0 none, 1 ByteRun1
    std::uint16_t transparent_color = 0;
};

[[nodiscard]] Lbm read_lbm(const ByteSource& source);

}  // namespace oa4::formats
