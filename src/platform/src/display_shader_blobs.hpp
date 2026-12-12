// Precompiled display effect shaders (#406, #437): one HLSL source per effect, compiled to DXIL (Direct3D 12), SPIR-V
// (Vulkan) and MSL (Metal) by scripts/gen-shaders.py. The .inc files are generated; do not edit them.
#pragma once

namespace oa4::platform::shaders {

// SPIR-V words must be 4-byte aligned for vkCreateShaderModule.
alignas(4) inline constexpr unsigned char kScanDxil[] = {
#include "shader_blobs/display_scan.dxil.inc"
};
alignas(4) inline constexpr unsigned char kMaskDxil[] = {
#include "shader_blobs/display_mask.dxil.inc"
};
alignas(4) inline constexpr unsigned char kGlowDxil[] = {
#include "shader_blobs/display_glow.dxil.inc"
};
alignas(4) inline constexpr unsigned char kPaletteDxil[] = {
#include "shader_blobs/display_palette.dxil.inc"
};
alignas(4) inline constexpr unsigned char kScanSpirv[] = {
#include "shader_blobs/display_scan.spv.inc"
};
alignas(4) inline constexpr unsigned char kMaskSpirv[] = {
#include "shader_blobs/display_mask.spv.inc"
};
alignas(4) inline constexpr unsigned char kGlowSpirv[] = {
#include "shader_blobs/display_glow.spv.inc"
};
alignas(4) inline constexpr unsigned char kPaletteSpirv[] = {
#include "shader_blobs/display_palette.spv.inc"
};
inline constexpr unsigned char kScanMsl[] = {
#include "shader_blobs/display_scan.msl.inc"
};
inline constexpr unsigned char kMaskMsl[] = {
#include "shader_blobs/display_mask.msl.inc"
};
inline constexpr unsigned char kGlowMsl[] = {
#include "shader_blobs/display_glow.msl.inc"
};
inline constexpr unsigned char kPaletteMsl[] = {
#include "shader_blobs/display_palette.msl.inc"
};
inline constexpr unsigned char kHdMsl[] = {
#include "shader_blobs/display_hd.msl.inc"
};
alignas(4) inline constexpr unsigned char kHdSpirv[] = {
#include "shader_blobs/display_hd.spv.inc"
};
alignas(4) inline constexpr unsigned char kHdDxil[] = {
#include "shader_blobs/display_hd.dxil.inc"
};

alignas(4) inline constexpr unsigned char kPicturesDxil[] = {
#include "shader_blobs/display_pictures.dxil.inc"
};
alignas(4) inline constexpr unsigned char kPicturesSpirv[] = {
#include "shader_blobs/display_pictures.spv.inc"
};
inline constexpr unsigned char kPicturesMsl[] = {
#include "shader_blobs/display_pictures.msl.inc"
};

}  // namespace oa4::platform::shaders
