// Additive full-screen composite for the per-material rim Bloom pass.

sampler2D BloomTexture : register(s0);

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    return float4(tex2D(BloomTexture, uv).rgb, 1.0);
}
