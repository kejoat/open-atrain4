// OpenA4 display effects (#406), pass 1: barrel distortion, scanlines, vignette. Own code (AGPL-3.0 / commercial), the
// techniques are common knowledge (scanline beam profile, barrel warp, radial vignette); no third-party shader code.
// Resource layout is SDL's for fragment shaders of the GPU renderer: texture+sampler in space2, uniforms in space3.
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
    float2 c = input.v_uv * 2.0 - 1.0;
    float2 uv = input.v_uv;
    if (g1.z > 0.0) {
        float2 s = c * (1.0 + g1.z * c.yx * c.yx);
        uv = s * 0.5 + 0.5;
        if (any(uv < 0.0) || any(uv > 1.0)) {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
    }
    float4 col = u_texture.Sample(u_sampler, uv) * input.v_color;
    // Row of the source grid: bright in the middle of a source row, darker towards its edges.
    float d = frac(uv.y * g0.y) * 2.0 - 1.0;
    float beam = 1.0 - g1.x * d * d;
    float vig = 1.0 - g1.w * dot(c, c) * 0.5;
    col.rgb = saturate(col.rgb * (beam * g2.x * vig));
    col.a = 1.0;
    return col;
}
