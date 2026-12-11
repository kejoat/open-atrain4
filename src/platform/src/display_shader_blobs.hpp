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
alignas(4) inline constexpr unsigned char kScanSpirv[] = {
#include "shader_blobs/display_scan.spv.inc"
};
alignas(4) inline constexpr unsigned char kMaskSpirv[] = {
#include "shader_blobs/display_mask.spv.inc"
};
inline constexpr unsigned char kScanMsl[] = {
#include "shader_blobs/display_scan.msl.inc"
};
inline constexpr unsigned char kMaskMsl[] = {
#include "shader_blobs/display_mask.msl.inc"
};

}  // namespace oa4::platform::shaders
