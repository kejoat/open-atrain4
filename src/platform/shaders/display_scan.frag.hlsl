// OpenA4 display effects (#406), pass 1: barrel distortion, scanlines, vignette. Own code (AGPL-3.0 / commercial), the
// techniques are common knowledge (scanline beam profile, barrel warp, radial vignette); no third-party shader code.
// Resource layout is SDL's for fragment shaders of the GPU renderer: texture+sampler in space2, uniforms in space3.
Texture2D u_texture : register(t0, space2);
SamplerState u_sampler : register(s0, space2);

cbuffer Params : register(b0, space3) {
    float4 g0;  // source grid w, h, destination w, h (pixels)
    float4 g1;  // scanline strength, mask strength, barrel k, vignette
    float4 g2;  // scanline gain, mask gain, scanline profile (0 = smooth beam, 1 = one dark row per source row), soft edge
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
    // Position inside the source row (0 = upper edge). The pattern is locked to the game's rows at any zoom.
    float row = uv.y * g0.y;
    float y = frac(row);
    float beam;
    if (g2.z > 0.5) {
        // Exactly 2x: the lower window row of every source row is dark.
        beam = y >= 0.5 ? 1.0 - g1.x : 1.0;
    } else {
        // Sine beam, dark at the row edges. Averaged over the pixel's footprint (w source rows) the cosine loses
        // sin(pi w) / (pi w) of its amplitude, which keeps non-integer zooms even and free of moire.
        float w = clamp(fwidth(row), 0.001, 1.0);
        float amp = sin(3.14159265 * w) / (3.14159265 * w);
        float dark = 0.5 + 0.5 * amp * cos(6.2831853 * y);
        beam = 1.0 - g1.x * dark;
    }
    float vig = 1.0 - g1.w * dot(c, c) * 0.5;
    // Soft edge: fades to black over g2.w * 6 % of the picture height at the window-position edges (not the warped uv).
    float fade = 1.0;
    if (g2.w > 0.0) {
        float2 w = g2.w * 0.06 * g0.w / g0.zw;
        float2 e = saturate(min(input.v_uv, 1.0 - input.v_uv) / w);
        e = e * e * (3.0 - 2.0 * e);
        fade = e.x * e.y;
    }
    col.rgb = saturate(col.rgb * (beam * g2.x * vig * fade));
    col.a = 1.0;
    return col;
}
