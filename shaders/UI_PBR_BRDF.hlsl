static const float PI = 3.14159265358979;

void EvaluateBRDFParts(float3 n, float3 v, float3 l, float3 diffuseColor, float3 f0,
                       float roughness, float metallic, out float3 diffuse,
                       out float3 specular)
{
    float3 h = normalize(v + l);
    float ndotl = saturate(dot(n, l));
    float ndotv = saturate(dot(n, v));
    float ndoth = saturate(dot(n, h));
    float vdoth = saturate(dot(v, h));

    float a = max(roughness * roughness, 0.001);
    float a2 = a * a;
    float denom = (ndoth * a2 - ndoth) * ndoth + 1.0;
    float d = a2 / max(PI * denom * denom, 1e-7);

    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    float gv = ndotv / max(ndotv * (1.0 - k) + k, 1e-6);
    float gl = ndotl / max(ndotl * (1.0 - k) + k, 1e-6);
    float g = gv * gl;

    float3 f = f0 + (1.0 - f0) * pow(1.0 - vdoth, 5.0);
    float3 spec = d * g * f / max(4.0 * ndotv * ndotl, 1e-5);
    float3 kd = (1.0 - f) * (1.0 - metallic);
    diffuse = kd * diffuseColor / PI * ndotl;
    specular = spec * ndotl;
}

float3 EvaluateBRDF(float3 n, float3 v, float3 l, float3 diffuseColor, float3 f0,
                    float roughness, float metallic)
{
    float3 diffuse;
    float3 specular;
    EvaluateBRDFParts(n, v, l, diffuseColor, f0, roughness, metallic, diffuse, specular);
    return diffuse + specular;
}

float2 EnvSphereUV(float3 direction)
{
    // skygfx envCarPS sphere-map lookup:
    // normalize(R.xy) * (R.z * 0.5 + 0.5), then flip Y.
    const float2 xy = direction.xy;
    const float len2 = dot(xy, xy);
    const float2 radial = len2 > 1e-8 ? xy * rsqrt(len2) : float2(0.0, 0.0);
    float2 position = radial * (clamp(direction.z, -1.0, 1.0) * 0.5 + 0.5);
    return position * float2(0.5, -0.5) + 0.5;
}

float3 EnvBRDFApprox(float3 specularColor, float roughness, float ndotv)
{
    // Unreal Engine mobile approximation. It is deliberately used instead of a
    // BRDF LUT so the plugin has no extra render-target resource to manage.
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    float4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * ndotv)) * r.x + r.y;
    float2 AB = float2(-1.04, 1.04) * a004 + r.zw;
    return specularColor * AB.x + AB.y;
}

void AddPointLightSplit(inout float3 diffuse, inout float3 specular,
                        float3 n, float3 v, float3 worldPos, float3 diffuseColor,
                        float3 f0, float roughness, float metallic, int index)
{
    float4 posRange = PointPosRange[index];
    float4 color = PointColor[index];
    float3 toLight = posRange.xyz - worldPos;
    float distanceSq = dot(toLight, toLight);
    float range = max(posRange.w, 0.01);
    float rangeSq = range * range;
    if (distanceSq >= rangeSq)
    {
        return;
    }

    float attenuation = saturate(1.0 - distanceSq / rangeSq);
    attenuation *= attenuation;
    attenuation /= 1.0 + distanceSq;
    float3 l = toLight * rsqrt(max(distanceSq, 1e-6));
    float3 diffusePart;
    float3 specularPart;
    EvaluateBRDFParts(n, v, l, diffuseColor, f0, roughness, metallic, diffusePart,
                      specularPart);
    const float3 scale = color.rgb * color.a * attenuation;
    diffuse += diffusePart * scale;
    specular += specularPart * scale;
}

void AddPointLight(inout float3 direct, float3 n, float3 v, float3 worldPos,
                   float3 diffuseColor, float3 f0, float roughness, float metallic,
                   int index)
{
    float3 diffuse = 0.0;
    float3 specular = 0.0;
    AddPointLightSplit(diffuse, specular, n, v, worldPos, diffuseColor, f0, roughness,
                       metallic, index);
    direct += diffuse + specular;
}

void AddSpotLightSplit(inout float3 diffuse, inout float3 specular,
                       float3 n, float3 v, float3 worldPos, float3 diffuseColor,
                       float3 f0, float roughness, float metallic, int index)
{
    float4 posRange = SpotPosRange[index];
    float4 dirCosOuter = SpotDirCosOuter[index];
    float4 color = SpotColor[index];
    float cosInner = SpotCosInner[index].x;
    float3 toLight = posRange.xyz - worldPos;
    float distanceSq = dot(toLight, toLight);
    float range = max(posRange.w, 0.01);
    float rangeSq = range * range;
    if (distanceSq >= rangeSq)
    {
        return;
    }

    float3 l = toLight * rsqrt(max(distanceSq, 1e-6));
    float dirLengthSq = dot(dirCosOuter.xyz, dirCosOuter.xyz);
    float cosine = dirLengthSq > 1e-8 ? dot(-l, dirCosOuter.xyz * rsqrt(dirLengthSq)) : 1.0;
    float spot = saturate((cosine - dirCosOuter.w) / max(cosInner - dirCosOuter.w, 1e-4));
    spot *= spot;

    float attenuation = saturate(1.0 - distanceSq / rangeSq);
    attenuation *= attenuation;
    attenuation /= 1.0 + distanceSq;
    float3 diffusePart;
    float3 specularPart;
    EvaluateBRDFParts(n, v, l, diffuseColor, f0, roughness, metallic, diffusePart,
                      specularPart);
    const float3 scale = color.rgb * color.a * attenuation * spot;
    diffuse += diffusePart * scale;
    specular += specularPart * scale;
}

void AddSpotLight(inout float3 direct, float3 n, float3 v, float3 worldPos,
                  float3 diffuseColor, float3 f0, float roughness, float metallic,
                  int index)
{
    float3 diffuse = 0.0;
    float3 specular = 0.0;
    AddSpotLightSplit(diffuse, specular, n, v, worldPos, diffuseColor, f0, roughness,
                      metallic, index);
    direct += diffuse + specular;
}

