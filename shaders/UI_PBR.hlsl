// UI_PBR.hlsl
// GTA San Andreas UI PBR pixel shader (Shader Model 3.0).
//
// The game's UI vertices are already transformed screen-space vertices
// (XYZRHW + diffuse + one texture coordinate set). The plugin therefore keeps
// the fixed-function vertex pipeline and replaces only the pixel shader, which
// preserves the original screen positions, UVs, vertex colours and blend states.


sampler2D BaseTexture      : register(s0);
sampler2D NormalTexture    : register(s1);
sampler2D RoughnessTexture : register(s2);
sampler2D MetallicTexture  : register(s3);
sampler2D AOTexture        : register(s4);
samplerCUBE EnvironmentCube : register(s6);
sampler2D RimLightTexture  : register(s7);
sampler2D RefractionNormalTexture : register(s8);
sampler2D RefractionMaskTexture   : register(s9);
sampler2D SceneColorTexture       : register(s10);
sampler2D RimSDFTexture           : register(s11);
sampler2D GlowMapTexture          : register(s12);
sampler2D EnvironmentSphereTexture : register(s15);

// c0..c3 camera / virtual plane
float4 CameraPosition   : register(c0);
float4 CameraRight      : register(c1);
float4 CameraUp         : register(c2);
float4 CameraForward    : register(c3);
float4 Viewport         : register(c4); // width, height, 1/width, 1/height
float4 VirtualParams    : register(c5); // distance, tanHalfFovX, tanHalfFovY, useCameraFacing

// c6..c9 material
float4 Material0        : register(c6); // defaultRoughness, defaultMetallic, normalStrength, baseColorMultiplier
float4 Material1        : register(c7); // AOMultiplier, defaultAO, roughnessMultiplier, metallicMultiplier
float4 MaterialFlags    : register(c8); // hasNormal, hasRoughness, hasMetallic, hasAO
float4 MaterialFlags2   : register(c9); // x = SunlightRimlight, globalSHValid, gamma, SpecularAAStrength

// c10..c13 lighting
float4 SunDirection     : register(c10); // xyz direction to sun, w intensity
float4 SunColor         : register(c11); // rgb, w ambient intensity
float4 AmbientColor     : register(c12); // rgb, w environment intensity
float4 Counts           : register(c13); // point count, total spot count, mip count, prefilter enabled

// c14..c22 irradiance SH
float4 SH[9] : register(c14);

// c23..c30 point lights
float4 PointPosRange[8] : register(c23);
float4 PointColor[8]    : register(c31);

// c39..c86 spot lights (vehicles + searchlights + sun-directionals)
float4 SpotPosRange[12]    : register(c39);
float4 SpotDirCosOuter[12] : register(c51);
float4 SpotColor[12]       : register(c63);
float4 SpotCosInner[12]    : register(c75);
float4 DebugParams      : register(c87); // x = DebugViewMode
float4 RimParams        : register(c88); // x = intensity, y = reserved, z = normal enabled, w = has mask
float4 DirRimA          : register(c89); // minWidth, maxWidth, widthCurve, directional enabled
float4 DirRimB          : register(c90); // minIntensity, maxIntensity, intensityCurve
float4 DirRimC          : register(c91); // minSaturation, maxSaturation, saturationCurve
float4 RefractionParams : register(c92); // x = global pixels, y = material multiplier, z = enabled, w = separate mask
float4 SceneSize        : register(c93); // captured scene texture size + reciprocal
float4 RimSdfParams     : register(c94); // x = SDF encoding range in source pixels
float4 BloomParams      : register(c95); // x = global enabled
float4 BloomDirA        : register(c96); // x/y = min/max intensity, z = curve, w = material enabled
float4 BloomDirB        : register(c97); // x/y = min/max saturation, z = saturation curve
float4 ReflectionParams : register(c98); // x = enabled, y = realtime SH valid, z = env spec valid, w = fixed cube
float4 LightCounts      : register(c99); // x=vehicle, y=searchlight, z=sunDirectional, w=total spot
float4 AmbientParams    : register(c100); // x = enable ambient light
float4 GlassParams      : register(c101); // x = glass enabled, z = glass refraction active, w = refract UI icon
float4 ReflectionIntensityParams : register(c102); // x = base PBR reflection intensity
float4 BrightnessParams : register(c103); // x = final PBR display brightness multiplier
float4 GlowParams       : register(c104); // x = effective multiplier, y = exposure, z = tone exposure, w = active

#include "UI_PBR_BRDF.hlsl"

float3 ToneMapPreserveChroma(float3 hdrColor, float exposure)
{
    float3 color = max(hdrColor, 0.0) * max(exposure, 0.0);
    const float maxChannel = max(color.r, max(color.g, color.b));
    if (maxChannel < 0.00001)
    {
        return 0.0;
    }
    const float mappedMax = maxChannel / (1.0 + maxChannel);
    return color * (mappedMax / maxChannel);
}

static const float2 kRimProbeDirs[16] = {
    float2(1.0, 0.0), float2(0.92387953, 0.38268343),
    float2(0.70710678, 0.70710678), float2(0.38268343, 0.92387953),
    float2(0.0, 1.0), float2(-0.38268343, 0.92387953),
    float2(-0.70710678, 0.70710678), float2(-0.92387953, 0.38268343),
    float2(-1.0, 0.0), float2(-0.92387953, -0.38268343),
    float2(-0.70710678, -0.70710678), float2(-0.38268343, -0.92387953),
    float2(0.0, -1.0), float2(0.38268343, -0.92387953),
    float2(0.70710678, -0.70710678), float2(0.92387953, -0.38268343)
};

struct PSInput
{
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

float3 SHIrradiance(float3 n)
{
    float x = n.x;
    float y = n.y;
    float z = n.z;

    float basis[9] = {
        0.2820948,
        0.4886025 * y,
        0.4886025 * z,
        0.4886025 * x,
        1.0925484 * x * y,
        1.0925484 * y * z,
        0.3153916 * (3.0 * z * z - 1.0),
        1.0925484 * x * z,
        0.5462742 * (x * x - y * y)
    };
    // Irradiance/pi (diffuse BRDF factor): A0/pi=1, A1/pi=2/3, A2/pi=1/4.
    float scale[9] = {
        1.0,
        0.6666667,
        0.6666667,
        0.6666667,
        0.25,
        0.25,
        0.25,
        0.25,
        0.25
    };

    float3 result = 0.0;
    [unroll]
    for (int i = 0; i < 9; ++i)
    {
        result += SH[i].rgb * (basis[i] * scale[i]);
    }
    return result;
}

float4 main(PSInput input, float4 screen : VPOS) : COLOR
{
    float gamma = max(MaterialFlags2.z, 1.0);
    float invGamma = 1.0 / gamma;
    int viewMode = (int)(DebugParams.x + 0.5);

    float2 uv = input.uv;
    // Derivatives must be evaluated outside dynamic branches. They are needed
    // by both the alpha-fallback rim probes and the optional SDF rim path.
    float2 uvDx = ddx(uv);
    float2 uvDy = ddy(uv);

    // Optional per-material glass refraction for this texture's own UI icon.
    // The refraction normal/mask are sampled at the original UV; the UI color
    // texture is then sampled at the displaced UV. Base PBR reflection uses its
    // own refraction sample later, so RefractUI=0 does not disable reflection
    // refraction.
    float2 materialUV = uv;
    if (GlassParams.z > 0.5 && GlassParams.w > 0.5)
    {
        const float4 uiRefrNormalSample = tex2D(RefractionNormalTexture, uv);
        const float3 uiRefrNormal = uiRefrNormalSample.xyz * 2.0 - 1.0;
        const float uiRawMask = RefractionParams.w > 0.5
            ? tex2D(RefractionMaskTexture, uv).r
            : uiRefrNormalSample.a;
        const float2 uiOffsetPx = uiRefrNormal.xy *
            (RefractionParams.x * RefractionParams.y) * saturate(uiRawMask);
        materialUV = clamp(uv + uvDx * uiOffsetPx.x + uvDy * uiOffsetPx.y,
                           float2(0.001, 0.001), float2(0.999, 0.999));
    }

    float2 materialUvDx = ddx(materialUV);
    float2 materialUvDy = ddy(materialUV);
    float4 rimSdfSample = tex2D(RimSDFTexture, materialUV);
    float rimSdfDistance =
        (rimSdfSample.r - 0.5) * 2.0 * RimSdfParams.x;
    float2 rimSdfGradient =
        float2(ddx(rimSdfSample.r), ddy(rimSdfSample.r)) * (2.0 * RimSdfParams.x);
    float4 baseSample = tex2D(BaseTexture, materialUV);
    float alpha = saturate(baseSample.a * input.color.a);
    // Preserve the original fixed-function texture * vertex-colour tint. Many
    // HUD elements (health, armour, menu highlights) rely on per-vertex RGB,
    // not only alpha.
    float3 tintedBase = saturate(baseSample.rgb * input.color.rgb);
    float3 base = pow(tintedBase, gamma) * Material0.w;

    // Reconstruct the virtual world-space surface point from the screen pixel.
    float2 screenUv = screen.xy * Viewport.zw;
    float2 ndc = float2(screenUv.x * 2.0 - 1.0, 1.0 - screenUv.y * 2.0);
    float3 ray = normalize(CameraForward.xyz +
                           CameraRight.xyz * (ndc.x * VirtualParams.y) +
                           CameraUp.xyz * (ndc.y * VirtualParams.z));
    float3 worldPos = CameraPosition.xyz + ray * VirtualParams.x;

    // The HUD is a two-sided billboard.
    //
    // The environment/reflection side faces the camera: its normal points from
    // the UI toward the viewer (-CameraForward) and its view vector is -ray.
    // This is the mirror-correct side: looking at the sun does not produce a
    // reflection of the sun, because the sun is behind the UI plane.
    //
    // Direct lights use the opposite side, which faces the scene/light:
    // normal = +CameraForward and view = +ray. This gives the expected HUD
    // behaviour: looking at the sun/headlights/streetlights lights the icon,
    // and lights behind/below the view do not. Keeping these two sides separate
    // preserves the camera-facing normal-map frame for reflections while making
    // direct lights front-lit.
    float3 vEnvironment = -ray;
    float3 vDirect = ray;

    // Never derive the tangent frame from UV derivatives: adjacent UI triangles
    // can have different derivatives and then produce a hard diagonal/straight
    // normal seam. The screen-space frame is constant for the whole plane:
    //   tangent   = screen +X
    //   bitangent = screen +Y (D3D texture V grows downward)
    // Direct3D normal maps use Y- (top-down), so the bitangent is +V (down) and
    // the green channel is sampled without an additional flip.
    float3 baseNormalEnvironment = normalize(-CameraForward.xyz);
    float3 baseNormalDirect = normalize(CameraForward.xyz);
    float3 tangent = normalize(CameraRight.xyz);
    float3 bitangent = -normalize(CameraUp.xyz);

    float3 nEnvironment = baseNormalEnvironment;
    float3 nDirect = baseNormalDirect;
    if (MaterialFlags.x > 0.5)
    {
        float3 normalSample = tex2D(NormalTexture, materialUV).xyz * 2.0 - 1.0;
        const float3 tangentNormal = tangent * (normalSample.x * Material0.z) +
                                     bitangent * (normalSample.y * Material0.z);
        nEnvironment = normalize(tangentNormal +
                                 baseNormalEnvironment * normalSample.z);
        nDirect = normalize(tangentNormal + baseNormalDirect * normalSample.z);
    }

    const float filteredRoughness =
        lerp(Material0.x, saturate(tex2D(RoughnessTexture, materialUV).r), MaterialFlags.y) *
        max(Material1.z, 0.0);
    const float rawRoughness = MaterialFlags.y > 0.5
        ? saturate(tex2Dlod(RoughnessTexture, float4(materialUV, 0.0, 0.0)).r)
        : Material0.x;
    float roughness = clamp(filteredRoughness, 0.04, 1.0);
    float metallic =
        lerp(Material0.y, saturate(tex2D(MetallicTexture, materialUV).r), MaterialFlags.z) *
        max(Material1.w, 0.0);
    float ao =
        lerp(Material1.y, saturate(tex2D(AOTexture, materialUV).r), MaterialFlags.w) *
        max(Material1.x, 0.0);
    metallic = saturate(metallic);

    // Screen-space Specular AA. The variance term is based on the GGX
    // alpha = roughness^2 variation across the pixel footprint. Strength 0
    // disables it and reproduces the original roughness exactly.
    const float roughnessAlpha = roughness * roughness;
    const float roughnessAlphaDx = ddx(roughnessAlpha);
    const float roughnessAlphaDy = ddy(roughnessAlpha);
    const float alphaVariance =
        (roughnessAlphaDx * roughnessAlphaDx + roughnessAlphaDy * roughnessAlphaDy) / 12.0 *
        max(MaterialFlags2.w, 0.0);
    const float roughnessAlphaAA = roughnessAlpha * roughnessAlpha + alphaVariance;
    const float roughnessAA = clamp(pow(saturate(roughnessAlphaAA), 0.25), 0.04, 1.0);

#ifdef UIPBR_LIGHT_DEBUG
    if (viewMode == 40)
    {
        const float v = pow(saturate(roughnessAA), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 42)
    {
        const float v = pow(saturate(rawRoughness), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 43)
    {
        const float v = pow(saturate(filteredRoughness), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 44)
    {
        const float v = pow(saturate(roughnessAA), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 45)
    {
        const float v = pow(saturate(alphaVariance), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 41)
    {
        const float v = pow(saturate(metallic), invGamma);
        return float4(v, v, v, 1.0);
    }
#endif

    // EmissiveIntensity/emissive.png were removed. GlowMap is the only
    // emission path.
    //
    // GlowMap RGB is both the emission color and its intensity. It is kept
    // separate from the ordinary textured surface and is masked by the UI's
    // base texture/vertex alpha. A dedicated sampler leaves rimlight independent.
    float4 glowSample = tex2D(GlowMapTexture, materialUV);
    float3 glowEmission = pow(saturate(glowSample.rgb), gamma);
    glowEmission *= GlowParams.x * max(GlowParams.y, 0.0);
    glowEmission *= alpha * saturate(GlowParams.w);

    float3 f0 = lerp(float3(0.04, 0.04, 0.04), base, metallic);
    float3 diffuseColor = base * (1.0 - metallic);
    float ndotv = saturate(dot(nEnvironment, vEnvironment));

    const int vehicleCount = (int)LightCounts.x;
    const int searchCount = (int)LightCounts.y;
    const int sunDirectionalCount = (int)LightCounts.z;

#ifdef UIPBR_LIGHT_DEBUG
    const bool baseLightDebug =
        viewMode == 6 || viewMode == 7 || viewMode == 39 || viewMode == 46 || viewMode == 47;
    if (baseLightDebug)
    {
        float3 debugDiffuse = 0.0;
        float3 debugSpecular = 0.0;

        if (SunDirection.w > 0.0 && dot(SunDirection.xyz, SunDirection.xyz) > 1e-8)
        {
            const float3 l = normalize(SunDirection.xyz);
            EvaluateBRDFParts(nDirect, vDirect, l, diffuseColor, f0, roughnessAA, metallic,
                              debugDiffuse, debugSpecular);
            const float3 sunScale = SunColor.rgb * SunDirection.w;
            debugDiffuse *= sunScale;
            debugSpecular *= sunScale;
        }
        [loop]
        for (int jSun = 0; jSun < 4; ++jSun)
        {
            if (jSun >= sunDirectionalCount)
            {
                break;
            }
            AddSpotLightSplit(debugDiffuse, debugSpecular, nDirect, vDirect, worldPos,
                              diffuseColor, f0, roughnessAA, metallic,
                              vehicleCount + searchCount + jSun);
        }

        const int pointCount = (int)Counts.x;
        [loop]
        for (int i = 0; i < 8; ++i)
        {
            if (i >= pointCount)
            {
                break;
            }
            AddPointLightSplit(debugDiffuse, debugSpecular, nDirect, vDirect, worldPos,
                               diffuseColor, f0, roughnessAA, metallic, i);
        }

        [loop]
        for (int jVehicle = 0; jVehicle < 4; ++jVehicle)
        {
            if (jVehicle >= vehicleCount)
            {
                break;
            }
            AddSpotLightSplit(debugDiffuse, debugSpecular, nDirect, vDirect, worldPos,
                              diffuseColor, f0, roughnessAA, metallic, jVehicle);
        }

        [loop]
        for (int jSearch = 0; jSearch < 4; ++jSearch)
        {
            if (jSearch >= searchCount)
            {
                break;
            }
            AddSpotLightSplit(debugDiffuse, debugSpecular, nDirect, vDirect, worldPos,
                              diffuseColor, f0, roughnessAA, metallic,
                              vehicleCount + jSearch);
        }

        const bool fullLight = viewMode == 6;
        const bool specularOnly =
            viewMode == 39 || viewMode == 46 || viewMode == 47;
        const float3 debugValue =
            fullLight ? debugDiffuse + debugSpecular
                      : (specularOnly ? debugSpecular : debugDiffuse);
        return float4(pow(saturate(debugValue), invGamma), alpha);
    }
    return float4(0.0, 0.0, 0.0, 0.0);
#endif

    float3 directPoints = 0.0;
    int pointCount = (int)Counts.x;
    [loop]
    for (int i = 0; i < 8; ++i)
    {
        if (i >= pointCount)
        {
            break;
        }
        AddPointLight(directPoints, nDirect, vDirect, worldPos, diffuseColor, f0, roughnessAA,
                      metallic, i);
    }

    float3 directVehicles = 0.0;
    [loop]
    for (int jVehicle = 0; jVehicle < 4; ++jVehicle)
    {
        if (jVehicle >= vehicleCount)
        {
            break;
        }
        AddSpotLight(directVehicles, nDirect, vDirect, worldPos, diffuseColor, f0, roughnessAA,
                     metallic, jVehicle);
    }

    float3 directSearchlights = 0.0;
    [loop]
    for (int jSearch = 0; jSearch < 4; ++jSearch)
    {
        if (jSearch >= searchCount)
        {
            break;
        }
        AddSpotLight(directSearchlights, nDirect, vDirect, worldPos, diffuseColor, f0, roughnessAA,
                     metallic, vehicleCount + jSearch);
    }

    float3 directSunDirectionals = 0.0;
    [loop]
    for (int jSun = 0; jSun < 4; ++jSun)
    {
        if (jSun >= sunDirectionalCount)
        {
            break;
        }
        AddSpotLight(directSunDirectionals, nDirect, vDirect, worldPos, diffuseColor, f0,
                     roughnessAA, metallic, vehicleCount + searchCount + jSun);
    }

    float3 directSun = 0.0;
    if (SunDirection.w > 0.0 && dot(SunDirection.xyz, SunDirection.xyz) > 1e-8)
    {
        float3 l = normalize(SunDirection.xyz);
        directSun = EvaluateBRDF(nDirect, vDirect, l, diffuseColor, f0, roughnessAA, metallic) *
                    SunColor.rgb * SunDirection.w;
    }
    float3 direct = directSun + directPoints + directVehicles + directSearchlights +
                    directSunDirectionals;

    float3 normalRim = 0.0;
    float3 directionalRim = 0.0;
    float3 bloomRimSource = 0.0;
    // Glow has no facing direction, so it uses the material's Bloom MaxIntensity
    // endpoint (the same full-strength magnitude requested for rim Bloom). Its
    // RGB is not desaturated by the rim saturation curve.
    float3 bloomGlowSource =
        glowEmission * saturate(BloomParams.x) * max(BloomDirA.y, 0.0);
#ifdef UIPBR_LIGHT_DEBUG
    float2 debugEdgeNormal = float2(0.0, 0.0);
    float debugFacing = 0.0;
    float debugRimWidth = 0.0;
    float debugEdgeDistance = 0.0;
    float debugBand = 0.0;
    float debugRimMask = 0.0;
#endif
    if (RimParams.z > 0.5 || DirRimA.w > 0.5)
    {
        // Rim colour/direction are accumulated from nearby point/spot lights.
        // Distance is measured from the UI virtual plane point to the light.
        float3 rimColor = 0.0;
        float3 rimDirSum = 0.0;
        // Optional per-material sun/moon rim contribution. This is deliberately
        // opt-in: [RimLight] SunlightRimlight=1 in the material.ini. It also
        // makes rimlight usable when deferred-light mods leave point/spot
        // lights empty, without enabling the behavior for every material.
        if (MaterialFlags2.x > 0.5 && SunDirection.w > 0.0)
        {
            rimColor = SunColor.rgb * SunDirection.w;
            rimDirSum = SunDirection.xyz * SunDirection.w;
        }

        int rimPointCount = (int)Counts.x;
        [loop]
        for (int p = 0; p < 8; ++p)
        {
            if (p >= rimPointCount)
            {
                break;
            }
            float4 posRange = PointPosRange[p];
            float4 color = PointColor[p];
            float3 toLight = posRange.xyz - worldPos;
            float distanceSq = dot(toLight, toLight);
            float range = max(posRange.w, 0.01);
            float rangeSq = range * range;
            if (distanceSq >= rangeSq)
            {
                continue;
            }
            float3 l = toLight * rsqrt(max(distanceSq, 1e-6));
            float proximity = saturate(1.0 - sqrt(distanceSq) / range);
            proximity *= proximity;
            float weight = color.a * proximity;
            rimColor += color.rgb * weight;
            rimDirSum += l * weight;
        }

        int rimSpotCount = (int)Counts.y;
        [loop]
        for (int s = 0; s < 12; ++s)
        {
            if (s >= rimSpotCount)
            {
                break;
            }
            float4 posRange = SpotPosRange[s];
            float4 dirCosOuter = SpotDirCosOuter[s];
            float4 color = SpotColor[s];
            float3 toLight = posRange.xyz - worldPos;
            float distanceSq = dot(toLight, toLight);
            float range = max(posRange.w, 0.01);
            float rangeSq = range * range;
            if (distanceSq >= rangeSq)
            {
                continue;
            }
            float3 l = toLight * rsqrt(max(distanceSq, 1e-6));
            float dirLengthSq = dot(dirCosOuter.xyz, dirCosOuter.xyz);
            float cosine = dirLengthSq > 1e-8 ?
                dot(-l, dirCosOuter.xyz * rsqrt(dirLengthSq)) : 1.0;
            float spot = saturate((cosine - dirCosOuter.w) /
                                  max(SpotCosInner[s].x - dirCosOuter.w, 1e-4));
            spot *= spot;
            float proximity = saturate(1.0 - sqrt(distanceSq) / range);
            proximity *= proximity;
            float weight = color.a * proximity * spot;
            rimColor += color.rgb * weight;
            rimDirSum += l * weight;
        }

        float rimMask = 1.0;
        if (RimParams.w > 0.5)
        {
            rimMask = saturate(tex2D(RimLightTexture, materialUV).r);
        }
#ifdef UIPBR_LIGHT_DEBUG
        debugRimMask = rimMask;
#endif
        float rimAlpha = saturate(alpha * 4.0);

        if (RimParams.z > 0.5)
        {
            // Whole-icon ordinary rim.
            normalRim = rimColor * rimMask * RimParams.x * rimAlpha;

            // Ordinary Rim has no directional edge facing, so its Bloom uses
            // the max intensity/saturation endpoint. This lets a material
            // with DirectionalRim=0 still produce RimLight Bloom.
            if (BloomParams.x > 0.5 && BloomDirA.w > 0.5 && RimParams.x > 0.0)
            {
                const float normalLum =
                    dot(rimColor, float3(0.2126, 0.7152, 0.0722));
                const float3 normalBloomColor =
                    lerp(float3(normalLum, normalLum, normalLum), rimColor,
                         BloomDirB.y);
                bloomRimSource += normalBloomColor *
                    (RimParams.x * BloomDirA.y) * rimMask * rimAlpha;
            }
        }

        if (DirRimA.w > 0.5)
        {
            float rimDirLen2 = dot(rimDirSum, rimDirSum);
            float2 light2D = float2(0.0, 0.0);
            if (rimDirLen2 > 1e-8)
            {
                float3 rimDir = rimDirSum * rsqrt(rimDirLen2);
                light2D = float2(dot(rimDir, CameraRight.xyz),
                                 -dot(rimDir, CameraUp.xyz));
            }

            float light2DLen2 = dot(light2D, light2D);
            float maxWidth = max(DirRimA.y, 0.0);
            if (light2DLen2 > 1e-8 && maxWidth > 0.01)
            {
                float2 light2DN = light2D * rsqrt(light2DLen2);
                float2 edgeNormal = float2(0.0, 0.0);
                float facing = 0.0;
                float width = 0.0;
                float band = 0.0;

                if (DirRimB.w > 0.5)
                {
                    // Optional SDF path: no alpha probing, no normal
                    // quantization. R encodes signed distance in source pixels
                    // and the screen-space gradient gives a continuous normal.
                    float sdfGradLen2 = dot(rimSdfGradient, rimSdfGradient);
                    if (sdfGradLen2 > 1e-8)
                    {
                        edgeNormal = -rimSdfGradient * rsqrt(sdfGradLen2);
                        facing = saturate(dot(edgeNormal, light2DN));
                        width = max(lerp(DirRimA.x, maxWidth,
                                         pow(facing, max(DirRimA.z, 0.01))),
                                    0.001);

                        const float gradientLength = sqrt(sdfGradLen2);
                        const float threshold =
                            max(width * gradientLength, 1e-4);
                        band = 1.0 - smoothstep(0.0, threshold, rimSdfDistance);
#ifdef UIPBR_LIGHT_DEBUG
                        debugEdgeDistance =
                            saturate(rimSdfDistance / max(RimSdfParams.x, 1.0));
#endif
                    }
                }
                else
                {
                    // Alpha compatibility path.
                    float2 outward = float2(0.0, 0.0);
                    [unroll]
                    for (int k = 0; k < 16; ++k)
                    {
                        float2 dir = kRimProbeDirs[k];
                        float2 off = dir * maxWidth;
                        float a = tex2D(BaseTexture,
                                        materialUV + materialUvDx * off.x +
                                            materialUvDy * off.y).a;
                        outward += dir * (1.0 - a);
                    }

                    float outwardLen2 = dot(outward, outward);
                    if (outwardLen2 > 1e-8)
                    {
                        edgeNormal = outward * rsqrt(outwardLen2);
                        facing = saturate(dot(edgeNormal, light2DN));
                        width = max(lerp(DirRimA.x, maxWidth,
                                         pow(facing, max(DirRimA.z, 0.01))),
                                    0.001);

                        float previousAlpha = baseSample.a;
                        float previousT = 0.0;
                        float edgeDistance = width;
                        [unroll]
                        for (int step = 0; step < 8; ++step)
                        {
                            const float t = ((float)step + 1.0) / 8.0;
                            const float2 sampleOffset = edgeNormal * (width * t);
                            const float a =
                                tex2D(BaseTexture,
                                      materialUV + materialUvDx * sampleOffset.x +
                                          materialUvDy * sampleOffset.y).a;
                            if (a < 0.5)
                            {
                                float lowT = previousT;
                                float highT = t;
                                float lowA = previousAlpha;
                                float highA = a;
                                // Refine the crossing with two bisection steps.
                                [unroll]
                                for (int refine = 0; refine < 2; ++refine)
                                {
                                    const float midT = (lowT + highT) * 0.5;
                                    const float2 midOffset =
                                        edgeNormal * (width * midT);
                                    const float midA =
                                        tex2D(BaseTexture,
                                              materialUV + materialUvDx * midOffset.x +
                                                  materialUvDy * midOffset.y).a;
                                    if (midA < 0.5)
                                    {
                                        highT = midT;
                                        highA = midA;
                                    }
                                    else
                                    {
                                        lowT = midT;
                                        lowA = midA;
                                    }
                                }
                                const float fraction =
                                    saturate((lowA - 0.5) /
                                             max(lowA - highA, 1e-4));
                                edgeDistance =
                                    width * lerp(lowT, highT, fraction);
                                break;
                            }
                            previousAlpha = a;
                            previousT = t;
                        }
                        band = 1.0 - smoothstep(0.0, 1.0, edgeDistance / width);
#ifdef UIPBR_LIGHT_DEBUG
                        debugEdgeDistance =
                            saturate(edgeDistance / max(width, 1e-4));
#endif
                    }
                }

#ifdef UIPBR_LIGHT_DEBUG
                debugEdgeNormal = edgeNormal;
                debugFacing = facing;
                debugRimWidth = saturate(width / max(maxWidth, 1e-4));
                debugBand = band;
#endif

                if (dot(edgeNormal, edgeNormal) > 0.5 && width > 0.0)
                {
                    float intensity = lerp(DirRimB.x, DirRimB.y,
                                           pow(facing, max(DirRimB.z, 0.01)));
                    float saturation = lerp(DirRimC.x, DirRimC.y,
                                            pow(facing, max(DirRimC.z, 0.01)));
                    float lum = dot(rimColor, float3(0.2126, 0.7152, 0.0722));
                    float3 rimColorSat = lerp(float3(lum, lum, lum), rimColor, saturation);
                    directionalRim = rimColorSat * intensity * band * rimMask * rimAlpha;

                    // The Bloom source is independent of the ordinary rim
                    // intensity/saturation curves, so Bloom can be tuned
                    // separately per material while still following facing.
                    if (BloomParams.x > 0.5 && BloomDirA.w > 0.5)
                    {
                        const float bloomIntensity =
                            lerp(BloomDirA.x, BloomDirA.y,
                                 pow(facing, max(BloomDirA.z, 0.01)));
                        const float bloomSaturation =
                            lerp(BloomDirB.x, BloomDirB.y,
                                 pow(facing, max(BloomDirB.z, 0.01)));
                        float3 bloomColor =
                            lerp(float3(lum, lum, lum), rimColor, bloomSaturation);
                        bloomRimSource +=
                            bloomColor * bloomIntensity * band * rimMask * rimAlpha;
                    }
                }
            }
        }
    }
    float3 rim = normalRim + directionalRim;

    float3 ambientDiffuse = 0.0;
    float3 ambientSpecular = 0.0;
    float3 reflection = reflect(-vEnvironment, nEnvironment);
    if (GlassParams.z > 0.5)
    {
        const float4 reflSample = tex2D(RefractionNormalTexture, uv);
        const float reflMask = RefractionParams.w > 0.5
            ? tex2D(RefractionMaskTexture, uv).r
            : reflSample.a;
        const float2 reflOffset =
            (reflSample.xy * 2.0 - 1.0) *
            (RefractionParams.x * RefractionParams.y) * saturate(reflMask) * Viewport.zw;
        reflection = normalize(
            reflection +
            tangent * (reflOffset.x * 2.0 * VirtualParams.y) +
            bitangent * (reflOffset.y * 2.0 * VirtualParams.z));
    }
    // Ambient diffuse comes directly from the timecyc ambient colour. The SH9
    // data is retained for compatibility but is not allowed to replace the
    // timecyc ambient colour.
    float3 ambientBase = AmbientColor.rgb;
    if (AmbientParams.x > 0.5)
    {
        ambientBase += 0.015;
    }
    ambientDiffuse = ambientBase * diffuseColor * ao;

    if (ReflectionParams.z > 0.5)
    {
        float lod = roughnessAA * max(Counts.z - 1.0, 0.0) * Counts.w;
        float3 environmentColor;
        if (ReflectionParams.w > 0.5)
        {
            environmentColor = texCUBElod(EnvironmentCube,
                                          float4(reflection, lod)).rgb;
        }
        else
        {
            environmentColor =
                tex2Dlod(EnvironmentSphereTexture,
                         float4(EnvSphereUV(reflection), 0.0, lod)).rgb;
        }
        float3 prefiltered = pow(saturate(environmentColor), gamma) * AmbientColor.w;
        float3 ab = EnvBRDFApprox(f0, roughnessAA, ndotv);
        ambientSpecular = prefiltered * ab * lerp(1.0, ao, 0.7) *
                          saturate(alpha * 4.0) * ReflectionIntensityParams.x;
    }
    else if (ReflectionParams.x > 0.5)
    {
        float3 ab = EnvBRDFApprox(f0, roughnessAA, ndotv);
        ambientSpecular = ambientBase * ab * saturate(alpha * 4.0) *
                          ReflectionIntensityParams.x;
    }

    // Debug views: 0 full, 1 base, 2 normal, 4 reflection, 5 ambient,
    // 6 sun-directional, 7 point, 8 rim, 9 directional rim, 10 refraction,
    // 24 vehicle, 25 searchlight, 26..35 glass.
#ifdef UIPBR_LIGHT_DEBUG
    if (viewMode == 11)
    {
        return float4(debugEdgeNormal.x * 0.5 + 0.5,
                      debugEdgeNormal.y * 0.5 + 0.5, 0.5, 1.0);
    }
    if (viewMode == 12)
    {
        return float4(debugFacing, debugFacing, debugFacing, 1.0);
    }
    if (viewMode == 13)
    {
        return float4(debugRimWidth, debugRimWidth, debugRimWidth, 1.0);
    }
    if (viewMode == 14)
    {
        return float4(debugEdgeDistance, debugEdgeDistance, debugEdgeDistance, 1.0);
    }
    if (viewMode == 15)
    {
        return float4(debugBand, debugBand, debugBand, 1.0);
    }
    if (viewMode == 16)
    {
        return float4(debugRimMask, debugRimMask, debugRimMask, 1.0);
    }
#endif
    if (viewMode == 18)
    {
        // Preserve Bloom chromaticity when the linear source is brighter than
        // the 8-bit RT can store. Clamping each channel independently would
        // drive all bright channels to 1.0 and turn colored light white;
        // normalizing by the largest component keeps the hue and only scales
        // the whole vector into [0,1].
        float3 bloomRaw = bloomRimSource + bloomGlowSource;
        const float bloomMax = max(bloomRaw.r, max(bloomRaw.g, bloomRaw.b));
        if (bloomMax > 1.0)
        {
            bloomRaw /= bloomMax;
        }
        return float4(pow(saturate(bloomRaw), invGamma), 1.0);
    }
    if (viewMode == 20)
    {
        // Raw fixed cubemap or realtime skygfx sphere-map at LOD 0.
        float3 rawEnvironment;
        if (ReflectionParams.w > 0.5)
        {
            rawEnvironment =
                texCUBElod(EnvironmentCube,
                           float4(normalize(reflection), 0.0)).rgb;
        }
        else
        {
            rawEnvironment =
                tex2Dlod(EnvironmentSphereTexture,
                         float4(EnvSphereUV(normalize(reflection)), 0.0, 0.0)).rgb;
        }
        return float4(pow(saturate(rawEnvironment), gamma), 1.0);
    }
    if (viewMode == 21)
    {
        return float4(normalize(reflection) * 0.5 + 0.5, 1.0);
    }
    if (viewMode == 22)
    {
        return float4(normalize(ray) * 0.5 + 0.5, 1.0);
    }
    if (viewMode == 23)
    {
        return float4(normalize(baseNormalEnvironment) * 0.5 + 0.5, 1.0);
    }
    if (viewMode == 2)
    {
        // Show the light-facing side used by direct lighting. The reflection
        // side uses the opposite base normal (see nEnvironment above).
        return float4(saturate(nDirect * 0.5 + 0.5), alpha);
    }

    float3 color;
    if (viewMode == 1)
    {
        color = base;
    }
    else if (viewMode == 4)
    {
        color = ambientSpecular;
    }
    else if (viewMode == 5)
    {
        color = ambientDiffuse;
    }
    else if (viewMode == 8)
    {
        color = rim;
    }
    else if (viewMode == 9)
    {
        color = directionalRim;
    }
    else if (viewMode == 10)
    {
        color = float3(0.0, 0.0, 0.0);
    }
    else
    {
        float3 pbrColor =
            (direct + ambientDiffuse + ambientSpecular + rim + glowEmission) *
            BrightnessParams.x;
        // Brightness is a linear exposure gain. Glow uses the reference
        // chroma-preserving tone curve; other materials retain the existing
        // hue-preserving max-channel normalization.
        if (GlowParams.w > 0.5)
        {
            pbrColor = ToneMapPreserveChroma(pbrColor, GlowParams.z);
        }
        else
        {
            const float pbrMax = max(pbrColor.r, max(pbrColor.g, pbrColor.b));
            if (pbrMax > 1.0)
            {
                pbrColor /= pbrMax;
            }
        }
        color = pbrColor;
    }

    float outAlpha = alpha;
    if (RefractionParams.z > 0.5)
    {
        // Refraction is independent of the base texture alpha. The mask is
        // either a separate texture or the refraction normal's alpha channel.
        float4 refrNormalSample = tex2D(RefractionNormalTexture, uv);
        float3 refrNormal = refrNormalSample.xyz * 2.0 - 1.0;
        float rawRefrMask = RefractionParams.w > 0.5 ?
            tex2D(RefractionMaskTexture, uv).r : refrNormalSample.a;
        rawRefrMask = saturate(rawRefrMask);

        // When there is no dedicated mask, keep refraction inside the base
        // silhouette. A full mask on a completely transparent base pixel is
        // still allowed: that is the intentional hollow-glass case.
        float refrMask = rawRefrMask;
        if (RefractionParams.w <= 0.5)
        {
            if (alpha > 0.001)
            {
                refrMask = min(rawRefrMask, alpha);
            }
            else
            {
                refrMask = rawRefrMask >= 0.5 ? rawRefrMask : 0.0;
            }
        }

        float2 sceneUV = screen.xy * SceneSize.zw;
        float2 offsetPx = refrNormal.xy *
            (RefractionParams.x * RefractionParams.y) * refrMask;
        float2 refrUV = clamp(sceneUV + offsetPx * SceneSize.zw,
                              float2(0.001, 0.001), float2(0.999, 0.999));
        float3 background =
            pow(saturate(tex2D(SceneColorTexture, sceneUV).rgb), gamma);
        float3 distorted =
            pow(saturate(tex2D(SceneColorTexture, refrUV).rgb), gamma);
        float3 refractedLayer = lerp(background, distorted, refrMask);

        if (viewMode == 10)
        {
            color = refractedLayer;
            outAlpha = 1.0;
        }
        else if (viewMode == 0 && refrMask > 0.0001)
        {
            // The refracted background and the UI must be pre-composited when
            // the base alpha is zero; otherwise the transparent hole would be
            // discarded by the UI's alpha blending.
            color = lerp(refractedLayer, color, alpha);
            outAlpha = 1.0;
        }
    }

    color = pow(saturate(color), invGamma);
    return float4(color, outAlpha);
}
