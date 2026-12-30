// UI_Glass.hlsl
// GTA San Andreas UI PBR glass pass (Shader Model 3.0).
//
// This pass renders the independent glass layer. It is drawn first with
// standard alpha blending (alpha = refraction mask), then the normal UI PBR
// pass draws the original UI pattern over it using the original BaseTexture
// alpha semantics. This preserves transparent BaseTexture holes while keeping
// the glass BRDF independent of BaseTexture alpha.
//
// Glass dynamic specular is independent of glass.png alpha and BaseTexture
// alpha. It is controlled only by glassmaterial.B and the grain's real lights.

sampler2D BaseTexture             : register(s0);
samplerCUBE EnvironmentCube       : register(s6);
sampler2D RefractionNormalTexture : register(s8);
sampler2D RefractionMaskTexture   : register(s9);
sampler2D SceneColorTexture       : register(s10);
sampler2D WorldColorTexture       : register(s11);
sampler2D GlassTexture            : register(s12);
sampler2D GlassMaterialTexture    : register(s13);
sampler2D GlassNormalTexture      : register(s14);
sampler2D EnvironmentSphereTexture : register(s15);

float4 CameraPosition   : register(c0);
float4 CameraRight      : register(c1);
float4 CameraUp         : register(c2);
float4 CameraForward    : register(c3);
float4 Viewport         : register(c4);
float4 VirtualParams    : register(c5);

float4 MaterialFlags2   : register(c9);  // z = gamma

float4 SunDirection     : register(c10);
float4 SunColor         : register(c11);
float4 AmbientColor     : register(c12);
float4 AmbientParams    : register(c100);
float4 Counts           : register(c13);

float4 PointPosRange[8] : register(c23);
float4 PointColor[8]    : register(c31);

float4 SpotPosRange[12]    : register(c39);
float4 SpotDirCosOuter[12] : register(c51);
float4 SpotColor[12]       : register(c63);
float4 SpotCosInner[12]    : register(c75);

float4 DebugParams      : register(c87);
float4 RefractionParams : register(c92);
float4 SceneSize        : register(c93);
float4 ReflectionParams : register(c98); // x = enabled, y = realtime valid, z = env valid, w = fixed
float4 LightCounts      : register(c99);
float4 GlassParams      : register(c101); // x = glass enabled, y = normal strength, z = refraction active
float4 ReflectionIntensityParams : register(c102); // x=base, y=glass reflection intensity
float4 GlassPBRParams   : register(c105); // x=metallic mult, y=roughness mult, z=AO mult, w=base color mult
float4 GlassPBRParams2  : register(c106); // x=SpecularAAStrength, y=brightness mult, z=reflection enabled, w=world-only snapshot valid

#include "UI_PBR_BRDF.hlsl"

struct PSInput
{
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

float4 main(PSInput input, float4 screen : VPOS) : COLOR
{
    const float gamma = max(MaterialFlags2.z, 1.0);
    const float invGamma = 1.0 / gamma;
    const int viewMode = (int)(DebugParams.x + 0.5);

    if (GlassParams.x <= 0.5)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const float2 uv = input.uv;
    const float4 baseSample = tex2D(BaseTexture, uv);
    const float baseAlpha = saturate(baseSample.a * input.color.a);

    const float2 screenUv = screen.xy * Viewport.zw;
    const float2 ndc = float2(screenUv.x * 2.0 - 1.0, 1.0 - screenUv.y * 2.0);
    const float3 ray = normalize(CameraForward.xyz +
                                 CameraRight.xyz * (ndc.x * VirtualParams.y) +
                                 CameraUp.xyz * (ndc.y * VirtualParams.z));
    const float3 worldPos = CameraPosition.xyz + ray * VirtualParams.x;
    const float3 vDirect = ray;
    const float3 baseNormalDirect = normalize(CameraForward.xyz);
    const float3 tangent = normalize(CameraRight.xyz);
    const float3 bitangent = -normalize(CameraUp.xyz);

    const float4 glassSample = tex2D(GlassTexture, uv);
    // glass.png RGB is colour data; alpha is linear opacity data.
    const float3 glassTint =
        pow(saturate(glassSample.rgb), gamma) * max(GlassPBRParams.w, 0.0);
    const float glassOpacity = saturate(glassSample.a);
    const float glassBrightness = max(GlassPBRParams2.y, 0.0);

    const float4 glassMaterialSample = tex2D(GlassMaterialTexture, uv);
    float glassRoughness =
        clamp(glassMaterialSample.r * max(GlassPBRParams.y, 0.0), 0.04, 1.0);
    const float glassAlpha = glassRoughness * glassRoughness;
    const float glassAlphaDx = ddx(glassAlpha);
    const float glassAlphaDy = ddy(glassAlpha);
    const float glassAlphaVariance =
        (glassAlphaDx * glassAlphaDx + glassAlphaDy * glassAlphaDy) / 12.0 *
        max(GlassPBRParams2.x, 0.0);
    const float glassRoughnessAA =
        clamp(pow(saturate(glassAlpha * glassAlpha + glassAlphaVariance), 0.25), 0.04, 1.0);
    const float glassMetallic =
        saturate(glassMaterialSample.g * max(GlassPBRParams.x, 0.0));
    const float glassSpecularMask = saturate(glassMaterialSample.b);

    const float4 glassNormalSample = tex2D(GlassNormalTexture, uv);
    const float3 glassNormalTangent = glassNormalSample.xyz * 2.0 - 1.0;
    const float normalStrength = max(GlassParams.y, 0.0);
    const float3 glassTangentPart =
        tangent * (glassNormalTangent.x * normalStrength) +
        bitangent * (glassNormalTangent.y * normalStrength);
    const float3 glassNormal = normalize(glassTangentPart +
                                         baseNormalDirect * glassNormalTangent.z);
    const float3 baseNormalEnvironment = normalize(-CameraForward.xyz);
    const float3 glassNormalEnvironment =
        normalize(glassTangentPart + baseNormalEnvironment * glassNormalTangent.z);
    const float3 vEnvironment = -ray;
    const float3 glassF0 = lerp(float3(0.04, 0.04, 0.04), glassTint, glassMetallic);

    // Plan 2: glassColor/opacity is the glass diffuse albedo, so it is lit by
    // direct lights and ambient light just like the base PBR surface.
    const float3 glassDiffuseColor =
        glassTint * glassOpacity * saturate(1.0 - glassMetallic);
    const float glassAO =
        saturate(glassMaterialSample.a * max(GlassPBRParams.z, 0.0));
    float3 glassAmbientBase = AmbientColor.rgb;
    if (AmbientParams.x > 0.5)
    {
        glassAmbientBase += 0.015;
    }
    const float3 glassAmbientLight =
        glassAmbientBase * glassDiffuseColor * glassAO;
    if (viewMode == 48)
    {
        return float4(pow(saturate(glassAmbientLight), invGamma), 1.0);
    }

    if (viewMode == 26)
    {
        return float4(pow(saturate(glassTint), invGamma), 1.0);
    }
    if (viewMode == 27)
    {
        const float v = pow(saturate(glassOpacity), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 28)
    {
        const float v = pow(saturate(glassRoughness), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 29)
    {
        const float v = pow(saturate(glassMetallic), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 30)
    {
        const float v = pow(saturate(glassSpecularMask), invGamma);
        return float4(v, v, v, 1.0);
    }
    if (viewMode == 31)
    {
        return float4(pow(saturate(glassNormal * 0.5 + 0.5), invGamma), 1.0);
    }

    float3 glassEnvironmentReflection = 0.0;
    if (viewMode == 0 || viewMode == 36 || viewMode == 38)
    {
        if (GlassPBRParams2.z > 0.5)
        {
            const float glassNdotV =
                saturate(dot(glassNormalEnvironment, vEnvironment));
            const float3 glassAb =
                EnvBRDFApprox(glassF0, glassRoughnessAA, glassNdotV);
            if (ReflectionParams.z > 0.5)
            {
                const float3 reflectionDir =
                    reflect(-vEnvironment, glassNormalEnvironment);
                const float lod =
                    glassRoughnessAA * max(Counts.z - 1.0, 0.0) * Counts.w;
                float3 rawEnvironment;
                if (ReflectionParams.w > 0.5)
                {
                    rawEnvironment =
                        texCUBElod(EnvironmentCube,
                                   float4(reflectionDir, lod)).rgb;
                }
                else
                {
                    rawEnvironment =
                        tex2Dlod(EnvironmentSphereTexture,
                                 float4(EnvSphereUV(reflectionDir), 0.0, lod)).rgb;
                }
                const float3 environmentColor =
                    pow(saturate(rawEnvironment), gamma) * AmbientColor.w;
                glassEnvironmentReflection =
                    environmentColor * glassAb * ReflectionIntensityParams.y;
            }
            else
            {
                glassEnvironmentReflection =
                    AmbientColor.rgb * glassAb * ReflectionIntensityParams.y;
            }
        }
    }
    if (viewMode == 36)
    {
        return float4(pow(saturate(glassEnvironmentReflection), invGamma), 1.0);
    }

    // Light debug modes are split into diffuse and specular. Compute only the
    // requested category so the full glass shader stays within ps_3_0's
    // temporary-register limit.

    #ifdef UIPBR_GLASS_DEBUG
    const bool glassLightDebug = viewMode == 32 || viewMode == 33 || viewMode == 34;
    if (glassLightDebug)
    {
        const bool showDiffuse = viewMode != 34;
        const float3 debugDiffuseColor =
            showDiffuse ? glassTint * glassOpacity * saturate(1.0 - glassMetallic)
                        : float3(0.0, 0.0, 0.0);
        float3 debugDiffuse = 0.0;
        float3 debugSpecular = 0.0;
        const int vehicleCount = (int)LightCounts.x;
        const int searchCount = (int)LightCounts.y;
        const int sunDirectionalCount = (int)LightCounts.z;

        if (SunDirection.w > 0.0 && dot(SunDirection.xyz, SunDirection.xyz) > 1e-8)
        {
            const float3 l = normalize(SunDirection.xyz);
            EvaluateBRDFParts(glassNormal, vDirect, l, debugDiffuseColor, glassF0,
                              glassRoughnessAA, glassMetallic, debugDiffuse, debugSpecular);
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
            AddSpotLightSplit(debugDiffuse, debugSpecular, glassNormal, vDirect, worldPos,
                              debugDiffuseColor, glassF0, glassRoughnessAA, glassMetallic,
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
            AddPointLightSplit(debugDiffuse, debugSpecular, glassNormal, vDirect, worldPos,
                               debugDiffuseColor, glassF0, glassRoughnessAA, glassMetallic, i);
        }
        [loop]
        for (int jVehicle = 0; jVehicle < 4; ++jVehicle)
        {
            if (jVehicle >= vehicleCount)
            {
                break;
            }
            AddSpotLightSplit(debugDiffuse, debugSpecular, glassNormal, vDirect, worldPos,
                              debugDiffuseColor, glassF0, glassRoughnessAA, glassMetallic,
                              jVehicle);
        }
        [loop]
        for (int jSearch = 0; jSearch < 4; ++jSearch)
        {
            if (jSearch >= searchCount)
            {
                break;
            }
            AddSpotLightSplit(debugDiffuse, debugSpecular, glassNormal, vDirect, worldPos,
                              debugDiffuseColor, glassF0, glassRoughnessAA, glassMetallic,
                              vehicleCount + jSearch);
        }

        const float3 specularPart = debugSpecular * glassSpecularMask;
        const float3 debugValue =
            viewMode == 32 ? debugDiffuse + specularPart
                           : (viewMode == 33 ? debugDiffuse : specularPart);
        return float4(pow(saturate(debugValue), invGamma), 1.0);
    }
    return float4(0.0, 0.0, 0.0, 0.0);
#endif
// Normal full glass lighting: glassColor is a diffuse albedo, so direct light
// is split into diffuse and specular. SpecularMask applies only to specular.
    float3 glassDirectDiffuse = 0.0;
    float3 glassDirectSpecular = 0.0;
    if (SunDirection.w > 0.0 && dot(SunDirection.xyz, SunDirection.xyz) > 1e-8)
    {
        const float3 l = normalize(SunDirection.xyz);
        EvaluateBRDFParts(glassNormal, vDirect, l, glassDiffuseColor, glassF0,
                          glassRoughnessAA, glassMetallic, glassDirectDiffuse,
                          glassDirectSpecular);
        const float3 sunScale = SunColor.rgb * SunDirection.w;
        glassDirectDiffuse *= sunScale;
        glassDirectSpecular *= sunScale;
    }

    const int pointCount = (int)Counts.x;
    [loop]
    for (int i = 0; i < 8; ++i)
    {
        if (i >= pointCount)
        {
            break;
        }
        AddPointLightSplit(glassDirectDiffuse, glassDirectSpecular, glassNormal, vDirect,
                           worldPos, glassDiffuseColor, glassF0, glassRoughnessAA,
                           glassMetallic, i);
    }

    const int vehicleCount = (int)LightCounts.x;
    const int searchCount = (int)LightCounts.y;
    [loop]
    for (int jVehicle = 0; jVehicle < 4; ++jVehicle)
    {
        if (jVehicle >= vehicleCount)
        {
            break;
        }
        AddSpotLightSplit(glassDirectDiffuse, glassDirectSpecular, glassNormal, vDirect,
                          worldPos, glassDiffuseColor, glassF0, glassRoughnessAA,
                          glassMetallic, jVehicle);
    }
    [loop]
    for (int jSearch = 0; jSearch < 4; ++jSearch)
    {
        if (jSearch >= searchCount)
        {
            break;
        }
        AddSpotLightSplit(glassDirectDiffuse, glassDirectSpecular, glassNormal, vDirect,
                          worldPos, glassDiffuseColor, glassF0, glassRoughnessAA,
                          glassMetallic, vehicleCount + jSearch);
    }
    const int sunDirectionalCount = (int)LightCounts.z;
    [loop]
    for (int jSun = 0; jSun < 4; ++jSun)
    {
        if (jSun >= sunDirectionalCount)
        {
            break;
        }
        AddSpotLightSplit(glassDirectDiffuse, glassDirectSpecular, glassNormal, vDirect,
                          worldPos, glassDiffuseColor, glassF0, glassRoughnessAA,
                          glassMetallic, vehicleCount + searchCount + jSun);
    }

    const float3 glassSpecular = glassDirectSpecular * glassSpecularMask;
    if (viewMode == 38)
    {
        // Final glass overlay pass above the UI. The C++ side uses premultiplied
        // alpha blending:
        //   result = glassColor * glassAlpha + glassSpecular + dest * (1-glassAlpha)
        // BaseTexture Alpha and refraction normal Alpha do not gate this layer.
        const float3 glassLit =
            (glassDirectDiffuse + glassAmbientLight + glassSpecular +
             glassEnvironmentReflection) *
            glassBrightness;
        const float3 source = pow(saturate(glassLit), invGamma);
        return float4(saturate(source), glassOpacity);
    }

    if (RefractionParams.z <= 0.5)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const float4 refrNormalSample = tex2D(RefractionNormalTexture, uv);
    const float3 refrNormal = refrNormalSample.xyz * 2.0 - 1.0;
    float rawRefrMask = RefractionParams.w > 0.5
        ? tex2D(RefractionMaskTexture, uv).r
        : refrNormalSample.a;
    rawRefrMask = saturate(rawRefrMask);

    float refrMask = rawRefrMask;
    if (RefractionParams.w <= 0.5)
    {
        if (baseAlpha > 0.001)
        {
            refrMask = min(rawRefrMask, baseAlpha);
        }
        else
        {
            refrMask = rawRefrMask >= 0.5 ? rawRefrMask : 0.0;
        }
    }

    const float2 sceneUV = screen.xy * SceneSize.zw;
    const float2 offsetPx = refrNormal.xy *
        (RefractionParams.x * RefractionParams.y) * refrMask;
    const float2 refrUV = clamp(sceneUV + offsetPx * SceneSize.zw,
                                float2(0.001, 0.001), float2(0.999, 0.999));
    const float3 background =
        pow(saturate(tex2D(SceneColorTexture, sceneUV).rgb), gamma);
    const float3 distorted =
        pow(saturate(tex2D(SceneColorTexture, refrUV).rgb), gamma);
    float3 refractedLayer = lerp(background, distorted, refrMask);
    if (GlassParams.w <= 0.5 && GlassPBRParams2.w > 0.5)
    {
        // RefractUI=0: refract the world-only snapshot, but keep previously
        // drawn UI visible and unrefracted. Pixels where the current
        // background already differs from the world-only snapshot are UI.
        const float3 worldBackground =
            pow(saturate(tex2D(WorldColorTexture, sceneUV).rgb), gamma);
        const float3 worldDistorted =
            pow(saturate(tex2D(WorldColorTexture, refrUV).rgb), gamma);
        const float3 worldRefracted = lerp(worldBackground, worldDistorted, refrMask);
        const float3 uiDifference = abs(background - worldBackground);
        const float uiStrength = saturate(max(uiDifference.r,
                                              max(uiDifference.g, uiDifference.b)));
        const float uiMask = step(0.0001, uiStrength);
        // Opaque UI pixels keep the unrefracted background. Semi-transparent
        // UI pixels still receive a fraction of the world refraction delta,
        // so the world behind the icon is refracted instead of disappearing.
        const float3 throughUI =
            background + (worldRefracted - worldBackground) * (1.0 - uiStrength);
        refractedLayer = lerp(worldRefracted, throughUI, uiMask);
    }
    const float3 tintedRefraction =
        lerp(refractedLayer, refractedLayer * glassTint, glassOpacity);
    if (viewMode == 37)
    {
        // Opaque refraction background pass. The glass color layer is applied
        // in the final overlay pass after the UI.
        return float4(pow(saturate(refractedLayer), invGamma), 1.0);
    }
    const float3 glassLayer =
        (tintedRefraction + glassDirectDiffuse + glassAmbientLight + glassSpecular +
         glassEnvironmentReflection) *
        glassBrightness;

    return float4(pow(saturate(glassLayer), invGamma), refrMask);
}

