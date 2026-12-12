// OpenA4 display effects (#439), glow pass: bright-pass and box downsample of the first pass's result into a small
// target (window size / divisor); the window code then adds that target back over the picture with additive blending
// and its linear upscale, which makes the soft blur. Own code (AGPL-3.0 / commercial); no third-party shader code.
Texture2D u_texture : register(t0, space2);
SamplerState u_sampler : register(s0, space2);  // linear

cbuffer Params : register(b0, space3) {
    float4 g0;  // source grid w, h, destination w, h (pixels; the input texture has the destination size)
    float4 g1;  // taps per axis, cell size in input pixels (divisor), gain, unused
    float4 g2;
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target {
    int n = (int)g1.x;
    float step_px = g1.y / g1.x;  // spacing of the bilinear taps inside one cell, in input pixels
    float2 texel = 1.0 / g0.zw;
    float3 sum = float3(0.0, 0.0, 0.0);
    [loop] for (int j = 0; j < n; ++j) {
        [loop] for (int i = 0; i < n; ++i) {
            float2 off = (float2(i, j) + 0.5 - 0.5 * g1.x) * step_px;
            float3 c = u_texture.Sample(u_sampler, input.v_uv + off * texel).rgb;
            float peak = max(c.r, max(c.g, c.b));
            sum += c * smoothstep(0.3, 0.9, peak);  // only the bright parts bloom
        }
    }
    return float4(saturate(sum / (g1.x * g1.x) * g1.z), 1.0);
}
