// OpenA4 GPU recolouring of HD art (#454, part of #25): the HD canvas (palette index plane + optional true-colour plane)
// through the palette shown now and the reference palette the true colours were anchored to. Own code (AGPL-3.0 /
// commercial). Integer arithmetic only, the same formula and rounding as render::TrueColourLookup / hd_pixel_colour
// (now + (colour - reference) * min(1, Y(now) / Y(reference)), integer luma, division truncating towards zero), so the
// result is byte-equal to render::to_rgba32(HdCanvas, ...) (checked by the --gpu-shot test and a Catch2 test).
Texture2D u_texture : register(t0, space2);  // the index plane, one byte per pixel (INDEX8)
SamplerState u_sampler : register(s0, space2);
Texture2D u_colours : register(t1, space2);  // RGBA32: bytes b, g, r of formats::pack_true_colour, flag in alpha
SamplerState u_colour_sampler : register(s1, space2);

cbuffer Params : register(b0, space3) {
    float4 g0;        // HD canvas w, h, unused, unused
    uint4 pal[128];   // palette now (elements 0..63) and reference palette (64..127), 4 colours per element
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

int3 unpack(uint v) {
    return int3((int)(v & 255u), (int)((v >> 8) & 255u), (int)((v >> 16) & 255u));
}

float4 main(PSInput input) : SV_Target {
    int2 p = int2(floor(input.v_uv * g0.xy));
    uint index = (uint)round(u_texture.Load(int3(p, 0)).r * 255.0);
    int3 now = unpack(pal[index >> 2][index & 3]);
    int3 rgb = now;
    float4 t = u_colours.Load(int3(p, 0));
    if ((int)round(t.a * 255.0) != 0) {
        int3 colour = int3((int)round(t.b * 255.0), (int)round(t.g * 255.0), (int)round(t.r * 255.0));
        int3 ref = unpack(pal[64 + (index >> 2)][index & 3]);
        int3 d = colour - ref;
        int yr = 299 * ref.r + 587 * ref.g + 114 * ref.b;
        int yn = 299 * now.r + 587 * now.g + 114 * now.b;
        if (yn < yr) {
            d = int3(d.r * yn / yr, d.g * yn / yr, d.b * yn / yr);
        }
        rgb = clamp(now + d, 0, 255);
    }
    return float4(float3(rgb) / 255.0, 1.0);
}
