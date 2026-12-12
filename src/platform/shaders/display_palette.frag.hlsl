// OpenA4 GPU palette lookup (#25): the 8-bit index canvas through a 256-colour palette, one to one into an RGBA
// target. Own code (AGPL-3.0 / commercial). Integer arithmetic only on the colour values, so the result is byte-equal to
// render::to_rgba32 (checked by the --gpu-shot test).
// The palettes live in a texture (#463): row 0 = base palette, row i + 1 = the palette of region i, 256 colours per
// row as RGBA8 bytes; only the region rectangles are in the uniform block (up to 64).
Texture2D u_texture : register(t0, space2);
SamplerState u_sampler : register(s0, space2);
Texture2D u_palettes : register(t1, space2);
SamplerState u_pal_sampler : register(s1, space2);

cbuffer Params : register(b0, space3) {
    float4 g0;        // canvas w, h, number of regions (0..64), unused
    int4 rects[64];   // region rectangles x0, y0, x1, y1 (end exclusive); later regions win
};

struct PSInput {
    float4 v_color : TEXCOORD0;  // SDL's D3D12 vertex shader exports location 0 = colour, 1 = uv, both as TEXCOORDn
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target {
    int2 p = int2(floor(input.v_uv * g0.xy));
    uint index = (uint)round(u_texture.Load(int3(p, 0)).r * 255.0);
    int row = 0;
    int n = (int)g0.z;
    for (int i = 0; i < n; ++i) {
        if (p.x >= rects[i].x && p.y >= rects[i].y && p.x < rects[i].z && p.y < rects[i].w) {
            row = i + 1;
        }
    }
    return float4(u_palettes.Load(int3((int)index, row, 0)).rgb, 1.0);
}
