// OpenA4 GPU recolouring of the HD picture layer (#463, part of #25): the layer as palette-independent planes (index
// plane, true-colour plane with a selector byte in its alpha) through the palettes of the moment, so a palette change
// (fade, night) needs no rebuild of the layer. Own code (AGPL-3.0 / commercial). Integer arithmetic only, the same
// formula as display_hd.frag.hlsl / render::TrueColourLookup, so the result is byte-equal to the CPU layer
// (HdComposer::build_pictures).
//   selector byte (alpha of the colour plane): 0 = no picture pixel (transparent), else bit 7 set;
//   bit 6 = the window palette applies (inside a palette-window area), bit 5 = true colour in the low 24 bits,
//   bits 0..4 = index of the reference palette.
// Palette texture rows: 0 = base palette, 1 = window palette, 2.. = the reference palettes.
Texture2D u_texture : register(t0, space2);  // the index plane (INDEX8)
SamplerState u_sampler : register(s0, space2);
Texture2D u_colours : register(t1, space2);  // RGBA32: bytes b, g, r, selector
SamplerState u_colour_sampler : register(s1, space2);
Texture2D u_palettes : register(t2, space2);  // 256 x 34 RGBA8
SamplerState u_pal_sampler : register(s2, space2);

cbuffer Params : register(b0, space3) {
    float4 g0;  // layer w, h, unused, unused
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

int3 palette_at(uint index, int row) {
    float4 c = u_palettes.Load(int3((int)index, row, 0));
    return int3((int)round(c.r * 255.0), (int)round(c.g * 255.0), (int)round(c.b * 255.0));
}

float4 main(PSInput input) : SV_Target {
    int2 p = int2(floor(input.v_uv * g0.xy));
    float4 t = u_colours.Load(int3(p, 0));
    int sel = (int)round(t.a * 255.0);
    if (sel == 0) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    uint index = (uint)round(u_texture.Load(int3(p, 0)).r * 255.0);
    int3 now = palette_at(index, (sel & 64) != 0 ? 1 : 0);
    int3 rgb = now;
    if ((sel & 32) != 0) {
        int3 colour = int3((int)round(t.b * 255.0), (int)round(t.g * 255.0), (int)round(t.r * 255.0));
        int3 ref = palette_at(index, 2 + (sel & 31));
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
