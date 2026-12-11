// OpenA4 display effects (#406), pass 2: aperture-grille colour stripes in window pixels. Own code (AGPL-3.0 /
// commercial); reads the intermediate target of pass 1 one to one.
Texture2D u_texture : register(t0, space2);
SamplerState u_sampler : register(s0, space2);

cbuffer Params : register(b0, space3) {
    float4 g0;  // source grid w, h, destination w, h (pixels)
    float4 g1;  // scanline strength, mask strength, barrel k, vignette
    float4 g2;  // scanline gain, mask gain, unused, unused
};

struct PSInput {
    float4 v_color : TEXCOORD0;  // SDL's D3D12 vertex shader exports location 0 = colour, 1 = uv, both as TEXCOORDn
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target {
    float4 col = u_texture.Sample(u_sampler, input.v_uv) * input.v_color;
    float2 px = floor(input.v_uv * g0.zw);
    float phase = px.x - 3.0 * floor(px.x / 3.0);  // 0, 1, 2: red, green, blue stripe
    float3 stripe = float3(phase < 0.5 ? 1.0 : 0.0, (phase > 0.5 && phase < 1.5) ? 1.0 : 0.0, phase > 1.5 ? 1.0 : 0.0);
    float3 mask = 1.0 - g1.y * 0.6 * (1.0 - stripe);
    col.rgb = saturate(col.rgb * mask * g2.y);
    col.a = 1.0;
    return col;
}
