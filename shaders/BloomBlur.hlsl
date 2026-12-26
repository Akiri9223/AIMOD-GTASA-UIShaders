// Separable 9-tap Gaussian blur for the per-material rim Bloom pass.
// BlurParams.xy = destination texel size, BlurParams.z = radius in pixels.
// Direction.xy = (1,0) for horizontal, (0,1) for vertical.

sampler2D SourceTexture : register(s0);
float4 BlurParams : register(c0);
float4 Direction : register(c1);

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    const float2 step = BlurParams.xy * Direction.xy * (BlurParams.z * 0.25);
    float3 sum = float3(0.0, 0.0, 0.0);
    float totalWeight = 0.0;

    [unroll]
    for (int i = -4; i <= 4; ++i)
    {
        const float weight = exp(-0.5 * (i * i) / 8.0);
        sum += tex2D(SourceTexture, uv + step * i).rgb * weight;
        totalWeight += weight;
    }

    return float4(sum / max(totalWeight, 1e-5), 1.0);
}
