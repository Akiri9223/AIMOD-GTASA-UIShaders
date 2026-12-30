#include "render/PbrRenderer.h"

#include "common/Log.h"
#include "generated/BloomBlur_PS.h"
#include "generated/BloomComposite_PS.h"
#include "generated/UI_Glass_PS.h"
#include "generated/UI_Glass_Debug_PS.h"
#include "generated/UI_PBR_PS.h"
#include "generated/UI_PBR_Debug_PS.h"
#include "graphics/D3DContext.h"
#include "render/GlowTimeline.h"

#include <CClock.h>

#include <RenderWare.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace uipbr {
namespace {

struct alignas(16) Float4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

Float4 MakeFloat4(float x, float y, float z, float w) {
    return Float4{x, y, z, w};
}

Float4 MakeFloat4(const Vec3& value, float w = 0.0f) {
    return Float4{value.x, value.y, value.z, w};
}

struct alignas(16) PbrConstants {
    Float4 cameraPosition;
    Float4 cameraRight;
    Float4 cameraUp;
    Float4 cameraForward;
    Float4 viewport;
    Float4 virtualParams;

    Float4 material0;
    Float4 material1;
    Float4 materialFlags;
    Float4 materialFlags2;

    Float4 sunDirection;
    Float4 sunColor;
    Float4 ambientColor;
    Float4 counts;

    Float4 sh[9];

    Float4 pointPosRange[8];
    Float4 pointColor[8];

    Float4 spotPosRange[12];
    Float4 spotDirCosOuter[12];
    Float4 spotColor[12];
    Float4 spotCosInner[12];
    Float4 debugParams;
    Float4 rimParams;
    Float4 dirRimA;
    Float4 dirRimB;
    Float4 dirRimC;
    Float4 refractionParams;
    Float4 sceneSize;
    Float4 rimSdfParams;
    Float4 bloomParams;
    Float4 bloomDirA;
    Float4 bloomDirB;
    Float4 reflectionParams;
    Float4 lightCounts;
    Float4 ambientParams;
    Float4 glassParams;
    Float4 reflectionIntensityParams;
    Float4 brightnessParams;
    Float4 glowParams;
    Float4 glassPBRParams;
    Float4 glassPBRParams2;
};

static_assert(sizeof(PbrConstants) == 107 * 16, "PbrConstants must match c0..c106");
static_assert(offsetof(PbrConstants, sunDirection) == 10 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, sh) == 14 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, pointPosRange) == 23 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, pointColor) == 31 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, spotPosRange) == 39 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, spotDirCosOuter) == 51 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, spotColor) == 63 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, spotCosInner) == 75 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, debugParams) == 87 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, rimParams) == 88 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, dirRimA) == 89 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, dirRimB) == 90 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, dirRimC) == 91 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, refractionParams) == 92 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, sceneSize) == 93 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, rimSdfParams) == 94 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, bloomParams) == 95 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, bloomDirA) == 96 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, bloomDirB) == 97 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, reflectionParams) == 98 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, lightCounts) == 99 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, ambientParams) == 100 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, glassParams) == 101 * 16, "shader constant layout");
static_assert(offsetof(PbrConstants, reflectionIntensityParams) == 102 * 16,
              "shader constant layout");
static_assert(offsetof(PbrConstants, brightnessParams) == 103 * 16,
              "shader constant layout");
static_assert(offsetof(PbrConstants, glowParams) == 104 * 16, "shader constant layout");

constexpr DWORD kUiFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

bool ToD3DPrimitive(int rwPrimitiveType, D3DPRIMITIVETYPE& out, int numVertices,
                    int& primitiveCount) {
    switch (rwPrimitiveType) {
    case rwPRIMTYPETRILIST:
        if (numVertices < 3 || (numVertices % 3) != 0) {
            return false;
        }
        out = D3DPT_TRIANGLELIST;
        primitiveCount = numVertices / 3;
        return true;
    case rwPRIMTYPETRISTRIP:
        if (numVertices < 3) {
            return false;
        }
        out = D3DPT_TRIANGLESTRIP;
        primitiveCount = numVertices - 2;
        return true;
    case rwPRIMTYPETRIFAN:
        if (numVertices < 3) {
            return false;
        }
        out = D3DPT_TRIANGLEFAN;
        primitiveCount = numVertices - 2;
        return true;
    default:
        return false;
    }
}

float CurrentGameHour() {
    return static_cast<float>(CClock::ms_nGameClockHours) +
           static_cast<float>(CClock::ms_nGameClockMinutes) / 60.0f;
}

void SetSampler(IDirect3DDevice9* device, DWORD stage) {
    device->SetSamplerState(stage, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(stage, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    device->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, FALSE);
    device->SetSamplerState(stage, D3DSAMP_MAXANISOTROPY, 1);
}

} // namespace

const char* ToString(EnvironmentSource source) {
    switch (source) {
    case EnvironmentSource::Skygfx:
        return "Skygfx";
    case EnvironmentSource::None:
    default:
        return "None";
    }
}

bool PbrRenderer::Initialize(IDirect3DDevice9* device, int maxTextures) {
    Shutdown();
    if (!device) {
        return false;
    }
    m_device = device;
    m_maxTextures = std::max(maxTextures, 1);

    if (FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_UI_PBR_PS),
                                         &m_pixelShader))) {
        Log::Error("IDirect3DDevice9::CreatePixelShader failed for embedded ps_3_0");
        m_pixelShader = nullptr;
        m_disabled = true;
        return false;
    }

    if (FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_BloomBlur_PS),
                                         &m_bloomBlurShader))) {
        Log::Warning("IDirect3DDevice9::CreatePixelShader failed for Bloom blur");
        m_bloomBlurShader = nullptr;
    }
    if (FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_BloomComposite_PS),
                                         &m_bloomCompositeShader))) {
        Log::Warning("IDirect3DDevice9::CreatePixelShader failed for Bloom composite");
        m_bloomCompositeShader = nullptr;
    }
    if (FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_UI_Glass_PS),
                                         &m_glassPixelShader))) {
        Log::Warning("IDirect3DDevice9::CreatePixelShader failed for glass pass");
        m_glassPixelShader = nullptr;
    }
    if (FAILED(device->CreatePixelShader(
            reinterpret_cast<const DWORD*>(g_UI_PBR_Debug_PS), &m_pixelShaderDebug))) {
        Log::Warning("IDirect3DDevice9::CreatePixelShader failed for PBR light debug");
        m_pixelShaderDebug = nullptr;
    }
    if (FAILED(device->CreatePixelShader(
            reinterpret_cast<const DWORD*>(g_UI_Glass_Debug_PS), &m_glassDebugShader))) {
        Log::Warning("IDirect3DDevice9::CreatePixelShader failed for glass light debug");
        m_glassDebugShader = nullptr;
    }

    if (!m_materialCache.Initialize(device, m_maxTextures)) {
        Log::Error("PBR material cache initialization failed");
        m_disabled = true;
        return false;
    }

    m_disabled = false;
    m_loggedFirstDraw = false;
    m_loggedTextureKeys.clear();
    m_sceneColor = nullptr;
    m_sceneColorValid = false;
    m_worldColor = nullptr;
    m_worldColorValid = false;
    m_sceneColorWidth = 0;
    m_sceneColorHeight = 0;
    Log::Info("PBR renderer initialized; embedded shader %u bytes",
              static_cast<unsigned int>(sizeof(g_UI_PBR_PS)));
    return true;
}

void PbrRenderer::Shutdown() {
    m_materialCache.Shutdown();
    ReleaseBloomTargets();
    if (m_bloomBlurShader) {
        m_bloomBlurShader->Release();
        m_bloomBlurShader = nullptr;
    }
    if (m_bloomCompositeShader) {
        m_bloomCompositeShader->Release();
        m_bloomCompositeShader = nullptr;
    }
    if (m_pixelShader) {
        m_pixelShader->Release();
        m_pixelShader = nullptr;
    }
    if (m_glassPixelShader) {
        m_glassPixelShader->Release();
        m_glassPixelShader = nullptr;
    }
    if (m_pixelShaderDebug) {
        m_pixelShaderDebug->Release();
        m_pixelShaderDebug = nullptr;
    }
    if (m_glassDebugShader) {
        m_glassDebugShader->Release();
        m_glassDebugShader = nullptr;
    }
    m_device = nullptr;
    m_disabled = false;
    m_sceneColor = nullptr;
    m_sceneColorValid = false;
    m_worldColor = nullptr;
    m_worldColorValid = false;
}

void PbrRenderer::OnDeviceLost() {
    m_materialCache.OnDeviceLost();
    ReleaseBloomTargets();
    if (m_bloomBlurShader) {
        m_bloomBlurShader->Release();
        m_bloomBlurShader = nullptr;
    }
    if (m_bloomCompositeShader) {
        m_bloomCompositeShader->Release();
        m_bloomCompositeShader = nullptr;
    }
    if (m_pixelShader) {
        m_pixelShader->Release();
        m_pixelShader = nullptr;
    }
    if (m_glassPixelShader) {
        m_glassPixelShader->Release();
        m_glassPixelShader = nullptr;
    }
    if (m_pixelShaderDebug) {
        m_pixelShaderDebug->Release();
        m_pixelShaderDebug = nullptr;
    }
    if (m_glassDebugShader) {
        m_glassDebugShader->Release();
        m_glassDebugShader = nullptr;
    }
    m_device = nullptr;
    m_disabled = true;
    m_sceneColor = nullptr;
    m_sceneColorValid = false;
    m_worldColor = nullptr;
    m_worldColorValid = false;
}

bool PbrRenderer::OnDeviceReset(IDirect3DDevice9* device) {
    return Initialize(device, m_maxTextures);
}

bool PbrRenderer::IsGlassDebugMode(DebugViewMode mode) const {
    const int value = static_cast<int>(mode);
    return (value >= static_cast<int>(DebugViewMode::GlassColor) && value <= 36) ||
           mode == DebugViewMode::GlassAmbientLight;
}

bool IsBaseLightDebugMode(DebugViewMode mode) {
    return mode == DebugViewMode::PBRLight || mode == DebugViewMode::PBRLightDiffuse ||
           mode == DebugViewMode::PBRLightSpecular ||
           mode == DebugViewMode::PBRRoughness ||
           mode == DebugViewMode::PBRMetallic ||
           mode == DebugViewMode::PBRRoughnessRaw ||
           mode == DebugViewMode::PBRRoughnessFiltered ||
           mode == DebugViewMode::PBRRoughnessAA ||
           mode == DebugViewMode::PBRRoughnessVariance ||
           mode == DebugViewMode::PBRLightSpecularBeforeAA ||
           mode == DebugViewMode::PBRLightSpecularAfterAA ||
           mode == DebugViewMode::EdgeNormal || mode == DebugViewMode::Facing ||
           mode == DebugViewMode::RimWidth || mode == DebugViewMode::EdgeDistance ||
           mode == DebugViewMode::RimBand || mode == DebugViewMode::RimMask;
}

bool IsGlassLightDebugMode(DebugViewMode mode) {
    return mode == DebugViewMode::GlassLight ||
           mode == DebugViewMode::GlassLightDiffuse ||
           mode == DebugViewMode::GlassLightSpecular;
}

bool PbrRenderer::RenderPrimitive(const TxdRegistry::TextureInfo& texture,
                                  const MaterialDefinition& material, RwIm2DVertex* vertices,
                                  int numVertices, int primitiveType, const CameraFrame& camera,
                                  const LightFrame& lights, const EnvironmentInput& environment,
                                  const LightingConfig& lightingConfig,
                                  const VirtualSurfaceConfig& virtualConfig) {
    if (!material.pbrEnabled && !material.glassEnabled) {
        return false;
    }
    if (IsGlassDebugMode(m_debugViewMode)) {
        if (RenderGlassPass(texture, material, vertices, numVertices, nullptr, 0,
                            primitiveType, camera, lights, environment, lightingConfig,
                            virtualConfig)) {
            return true;
        }
    } else if (m_debugViewMode == DebugViewMode::Full) {
        if (material.glassEnabled) {
            RenderGlassPass(texture, material, vertices, numVertices, nullptr, 0,
                            primitiveType, camera, lights, environment, lightingConfig,
                            virtualConfig, 37, false);
        }
        const int baseViewMode =
            material.pbrEnabled ? -1 : static_cast<int>(DebugViewMode::BaseColor);
        const bool baseOk =
            RenderInternal(texture, material, vertices, numVertices, nullptr, 0, primitiveType,
                           camera, lights, environment, lightingConfig, virtualConfig,
                           baseViewMode, true, false, true);
        if (baseOk && material.glassEnabled) {
            RenderGlassPass(texture, material, vertices, numVertices, nullptr, 0,
                            primitiveType, camera, lights, environment, lightingConfig,
                            virtualConfig, 38, true);
        }
        return baseOk;
    } else if (m_debugViewMode == DebugViewMode::Refraction &&
               !material.pbrEnabled && material.glassEnabled) {
        // Refraction is otherwise a base PBR debug view. When the base PBR
        // surface is disabled, show the glass refraction background instead of
        // dropping the debug draw entirely.
        return RenderGlassPass(texture, material, vertices, numVertices, nullptr, 0,
                               primitiveType, camera, lights, environment, lightingConfig,
                               virtualConfig, 37, false);
    }
    if (!material.pbrEnabled) {
        return false;
    }
    return RenderInternal(texture, material, vertices, numVertices, nullptr, 0, primitiveType,
                          camera, lights, environment, lightingConfig, virtualConfig);
}

bool PbrRenderer::RenderIndexed(const TxdRegistry::TextureInfo& texture,
                                const MaterialDefinition& material, RwIm2DVertex* vertices,
                                int numVertices, const unsigned short* indices, int numIndices,
                                const CameraFrame& camera, const LightFrame& lights,
                                const EnvironmentInput& environment,
                                const LightingConfig& lightingConfig,
                                const VirtualSurfaceConfig& virtualConfig) {
    if (!indices || numIndices < 3 || (numIndices % 3) != 0) {
        return false;
    }
    if (!material.pbrEnabled && !material.glassEnabled) {
        return false;
    }
    if (IsGlassDebugMode(m_debugViewMode)) {
        if (RenderGlassPass(texture, material, vertices, numVertices, indices, numIndices,
                            rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                            virtualConfig)) {
            return true;
        }
    } else if (m_debugViewMode == DebugViewMode::Full) {
        if (material.glassEnabled) {
            RenderGlassPass(texture, material, vertices, numVertices, indices, numIndices,
                            rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                            virtualConfig, 37, false);
        }
        const int baseViewMode =
            material.pbrEnabled ? -1 : static_cast<int>(DebugViewMode::BaseColor);
        const bool baseOk =
            RenderInternal(texture, material, vertices, numVertices, indices, numIndices,
                           rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                           virtualConfig, baseViewMode, true, false, true);
        if (baseOk && material.glassEnabled) {
            RenderGlassPass(texture, material, vertices, numVertices, indices, numIndices,
                            rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                            virtualConfig, 38, true);
        }
        return baseOk;
    } else if (m_debugViewMode == DebugViewMode::Refraction &&
               !material.pbrEnabled && material.glassEnabled) {
        return RenderGlassPass(texture, material, vertices, numVertices, indices, numIndices,
                               rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                               virtualConfig, 37, false);
    }
    if (!material.pbrEnabled) {
        return false;
    }
    const bool success =
        RenderInternal(texture, material, vertices, numVertices, indices, numIndices,
                       rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                       virtualConfig);
    const bool rimBloom =
        material.rimEnabled &&
        (material.directionalRimLight ||
         (material.rimLight && material.rimIntensity > 0.0f));
    if (success && m_debugViewMode == DebugViewMode::Full && material.bloomEnabled &&
        (rimBloom || material.glowEnabled)) {
        RenderBloom(material, texture, vertices, numVertices, indices, numIndices,
                    rwPRIMTYPETRILIST, camera, lights, environment, lightingConfig,
                    virtualConfig);
    }
    return success;
}

bool PbrRenderer::RenderInternal(const TxdRegistry::TextureInfo& texture,
                                 const MaterialDefinition& material, RwIm2DVertex* vertices,
                                 int numVertices, const unsigned short* indices, int numIndices,
                                 int primitiveType, const CameraFrame& camera,
                                 const LightFrame& lights, const EnvironmentInput& environment,
                                 const LightingConfig& lightingConfig,
                                 const VirtualSurfaceConfig& virtualConfig, int viewModeOverride,
                                 bool allowBloom, bool skipStateGuard, bool disableRefraction) {
    if (m_disabled || !m_device || !m_pixelShader ||
        (!texture.texture && !texture.d3dTexture) || !vertices || numVertices <= 0) {
        ++m_stats.fallbackDraws;
        return false;
    }

    PbrMaterialCache::Acquired maps;
    if (!m_materialCache.Acquire(material, maps)) {
        ++m_stats.fallbackDraws;
        return false;
    }

    D3DPRIMITIVETYPE d3dPrimitive = D3DPT_TRIANGLELIST;
    int primitiveCount = 0;
    if (indices) {
        d3dPrimitive = D3DPT_TRIANGLELIST;
        primitiveCount = numIndices / 3;
    } else if (!ToD3DPrimitive(primitiveType, d3dPrimitive, numVertices, primitiveCount)) {
        ++m_stats.fallbackDraws;
        return false;
    }

    D3DContext& context = D3DContext::Instance();
    D3DContext::StateGuard stateGuard(context);
    if (!skipStateGuard && !stateGuard.Capture()) {
        ++m_stats.fallbackDraws;
        return false;
    }

    IDirect3DBaseTexture9* baseD3DTexture = nullptr;
    bool success = false;
    do {
        PbrConstants constants{};
        if (!BuildConstants(material, maps, camera, lights, environment, lightingConfig,
                            virtualConfig, &constants, viewModeOverride, disableRefraction, false)) {
            break;
        }

        // Save the texture that was bound before PBR. Capturing this after
        // binding the PBR base texture used to restore the PBR texture back
        // over the game state at the end of the draw.
        m_device->GetTexture(0, &baseD3DTexture);

        // The Im2D path rebinds the game's RwTexture so RW's state cache stays
        // coherent. Direct D3D UI has no RwTexture and binds its D3D texture
        // directly.
        if (texture.texture) {
            RwD3D9SetTexture(texture.texture, 0);
        } else {
            m_device->SetTexture(0, texture.d3dTexture);
        }
        m_device->SetTexture(1, maps.normal);
        m_device->SetTexture(2, maps.roughness);
        m_device->SetTexture(3, maps.metallic);
        m_device->SetTexture(4, maps.ao);
        const bool useFixedCubemap =
            material.reflectionEnabled && material.cubemapReflectionEnabled &&
            maps.hasFixedCubemap && maps.fixedCubemap;
        m_device->SetTexture(6, useFixedCubemap ? maps.fixedCubemap : nullptr);
        m_device->SetTexture(7, maps.rimLight);
        m_device->SetTexture(8, maps.refractionNormal);
        m_device->SetTexture(9, maps.refractionMask);
        m_device->SetTexture(10, m_sceneColor);
        m_device->SetTexture(11, maps.rimSdf);
        m_device->SetTexture(12, maps.glowMap);
        if (environment.reflectionTexture) {
            RwD3D9SetTexture(environment.reflectionTexture, 15);
        } else {
            m_device->SetTexture(15, nullptr);
        }

        // Preserve the game's sampler filter/addressing for the base texture so
        // tiled/atlas UVs keep their original wrap behaviour. Only the PBR
        // auxiliary samplers are forced to filter/clamp.
        m_device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
        for (DWORD stage = 1; stage < 12; ++stage) {
            SetSampler(m_device, stage);
        }
        SetSampler(m_device, 12);
        SetSampler(m_device, 15);

        m_device->SetVertexShader(nullptr);
        const DebugViewMode effectiveViewMode =
            viewModeOverride >= 0 ? static_cast<DebugViewMode>(viewModeOverride)
                                  : m_debugViewMode;
        m_device->SetPixelShader(
            (IsBaseLightDebugMode(effectiveViewMode) && m_pixelShaderDebug)
                ? m_pixelShaderDebug
                : m_pixelShader);
        m_device->SetFVF(kUiFvf);
        m_device->SetRenderState(D3DRS_LIGHTING, FALSE);
        m_device->SetRenderState(D3DRS_FOGENABLE, FALSE);
        m_device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        m_device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
        // A hollow base texture must still reach the shader so refraction can
        // fill its transparent center. The StateGuard restores the game's
        // original alpha-test state after the draw.
        m_device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        m_device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        m_device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        m_device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        if (FAILED(m_device->SetPixelShaderConstantF(
                0, reinterpret_cast<const float*>(&constants), sizeof(PbrConstants) / 16))) {
            break;
        }

        HRESULT drawResult = E_FAIL;
        if (indices) {
            drawResult = m_device->DrawIndexedPrimitiveUP(
                D3DPT_TRIANGLELIST, 0, static_cast<UINT>(numVertices),
                static_cast<UINT>(primitiveCount), indices, D3DFMT_INDEX16, vertices,
                sizeof(RwIm2DVertex));
        } else {
            drawResult = m_device->DrawPrimitiveUP(d3dPrimitive, static_cast<UINT>(primitiveCount),
                                                   vertices, sizeof(RwIm2DVertex));
        }
        if (FAILED(drawResult)) {
            break;
        }
        success = true;
    } while (false);

    if (!skipStateGuard) {
        stateGuard.Restore();
    }
    if (baseD3DTexture) {
        m_device->SetTexture(0, baseD3DTexture);
        baseD3DTexture->Release();
        baseD3DTexture = nullptr;
    }
    if (success) {
        if (viewModeOverride < 0) {
            ++m_stats.pbrDraws;
            m_stats.vertices += static_cast<std::uint64_t>(numVertices);
        }
        if (viewModeOverride < 0) {
        const std::string textureKey = texture.txdName + "/" + texture.textureName;
        const bool firstForTexture = m_loggedTextureKeys.insert(textureKey).second;
        if (!m_loggedFirstDraw || (firstForTexture && m_loggedTextureKeys.size() <= 32)) {
            m_loggedFirstDraw = true;
            Log::Info("%s PBR draw: txd=%s tex=%s env=%d source=%s mips=%d "
                      "points=%d spots=%d sun=%.3f ambient=(%.3f,%.3f,%.3f) "
                      "hasN/R/M/AO=%d/%d/%d/%d rough=%.2f metal=%.2f aa=%.2f view=%s normal=%s "
                      "rim=%d mask=%d dir=%d fixedCube=%d glass=%d glow=%d",
                      firstForTexture ? "new" : "first", texture.txdName.c_str(),
                      texture.textureName.c_str(), environment.valid ? 1 : 0,
                      ToString(environment.source), environment.mipCount,
                      lights.pointCount, lights.spotCount, lights.sunIntensity,
                      lights.ambient.x, lights.ambient.y, lights.ambient.z,
                      maps.hasNormal ? 1 : 0, maps.hasRoughness ? 1 : 0,
                      maps.hasMetallic ? 1 : 0, maps.hasAO ? 1 : 0,
                      material.roughness, material.metallic,
                      material.specularAAStrength, ToString(m_debugViewMode),
                      maps.hasNormal ? "normal-map" : "screen-plane",
                      material.rimEnabled && material.rimLight ? 1 : 0,
                      maps.hasRimLightMask ? 1 : 0,
                      material.rimEnabled && material.directionalRimLight ? 1 : 0,
                      maps.hasFixedCubemap ? 1 : 0,
                      (material.glassEnabled && maps.hasGlassColor &&
                       maps.hasGlassMaterial && maps.hasGlassNormal)
                          ? 1
                          : 0,
                      (material.glowEnabled && maps.hasGlowMap) ? 1 : 0);
        }
        }
    } else {
        if (viewModeOverride < 0) {
            ++m_stats.failedDraws;
            Log::Error("PBR draw failed; falling back to original UI path");
        }
    }
    const bool rimBloom =
        material.rimEnabled &&
        (material.directionalRimLight ||
         (material.rimLight && material.rimIntensity > 0.0f));
    const bool glowBloom = material.glowEnabled && maps.hasGlowMap;
    if (success && allowBloom && viewModeOverride < 0 &&
        m_debugViewMode == DebugViewMode::Full && material.bloomEnabled &&
        (rimBloom || glowBloom)) {
        RenderBloom(material, texture, vertices, numVertices, indices, numIndices, primitiveType,
                    camera, lights, environment, lightingConfig, virtualConfig);
    }
    return success;
}

bool PbrRenderer::EnsureBloomTargets() {
    if (!m_device) {
        return false;
    }
    IDirect3DSurface9* target = nullptr;
    if (FAILED(m_device->GetRenderTarget(0, &target)) || !target) {
        return false;
    }
    D3DSURFACE_DESC desc{};
    const HRESULT descResult = target->GetDesc(&desc);
    target->Release();
    if (FAILED(descResult) || desc.Width == 0 || desc.Height == 0) {
        return false;
    }
    if (m_bloomWidth == static_cast<int>(desc.Width) &&
        m_bloomHeight == static_cast<int>(desc.Height) && m_bloomSource &&
        m_bloomSourceSurface && m_bloomScratch && m_bloomScratchSurface) {
        return true;
    }

    ReleaseBloomTargets();
    const auto createTarget = [this, &desc](IDirect3DTexture9** texture,
                                            IDirect3DSurface9** surface) -> bool {
        if (FAILED(m_device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET,
                                           D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, texture,
                                           nullptr))) {
            return false;
        }
        if (FAILED((*texture)->GetSurfaceLevel(0, surface))) {
            (*texture)->Release();
            *texture = nullptr;
            return false;
        }
        return true;
    };
    if (!createTarget(&m_bloomSource, &m_bloomSourceSurface) ||
        !createTarget(&m_bloomScratch, &m_bloomScratchSurface)) {
        ReleaseBloomTargets();
        return false;
    }
    m_bloomWidth = static_cast<int>(desc.Width);
    m_bloomHeight = static_cast<int>(desc.Height);
    return true;
}

void PbrRenderer::ReleaseBloomTargets() {
    if (m_bloomSourceSurface) {
        m_bloomSourceSurface->Release();
        m_bloomSourceSurface = nullptr;
    }
    if (m_bloomScratchSurface) {
        m_bloomScratchSurface->Release();
        m_bloomScratchSurface = nullptr;
    }
    if (m_bloomSource) {
        m_bloomSource->Release();
        m_bloomSource = nullptr;
    }
    if (m_bloomScratch) {
        m_bloomScratch->Release();
        m_bloomScratch = nullptr;
    }
    m_bloomWidth = 0;
    m_bloomHeight = 0;
}

bool PbrRenderer::DrawBloomFullscreen(IDirect3DPixelShader9* shader, IDirect3DTexture9* source,
                                      float dirX, float dirY, float radius, bool additive) {
    if (!m_device || !shader || !source || m_bloomWidth <= 0 || m_bloomHeight <= 0) {
        return false;
    }
    struct ScreenVertex {
        float x, y, z, rhw;
        float u, v;
    };
    const float w = static_cast<float>(m_bloomWidth);
    const float h = static_cast<float>(m_bloomHeight);
    const ScreenVertex vertices[6] = {
        {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
        {w, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f},
        {w, h, 0.0f, 1.0f, 1.0f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
        {w, h, 0.0f, 1.0f, 1.0f, 1.0f},
        {0.0f, h, 0.0f, 1.0f, 0.0f, 1.0f},
    };

    m_device->SetTexture(0, source);
    m_device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    m_device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    m_device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    m_device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    m_device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    m_device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
    m_device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    m_device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    m_device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);

    m_device->SetVertexShader(nullptr);
    m_device->SetPixelShader(shader);
    m_device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    m_device->SetRenderState(D3DRS_LIGHTING, FALSE);
    m_device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    m_device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    m_device->SetRenderState(D3DRS_ZENABLE, FALSE);
    m_device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    m_device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    m_device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    m_device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    m_device->SetRenderState(D3DRS_COLORWRITEENABLE,
                             D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                 D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
    m_device->SetRenderState(D3DRS_ALPHABLENDENABLE, additive ? TRUE : FALSE);
    if (additive) {
        m_device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        m_device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        m_device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    }

    if (shader == m_bloomBlurShader) {
        const float constants[8] = {
            1.0f / w, 1.0f / h, radius, 0.0f, dirX, dirY, 0.0f, 0.0f,
        };
        m_device->SetPixelShaderConstantF(0, constants, 2);
    }

    const HRESULT result =
        m_device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, vertices, sizeof(ScreenVertex));
    return SUCCEEDED(result);
}

bool PbrRenderer::RenderBloom(const MaterialDefinition& material,
                              const TxdRegistry::TextureInfo& texture, RwIm2DVertex* vertices,
                              int numVertices, const unsigned short* indices, int numIndices,
                              int primitiveType, const CameraFrame& camera,
                              const LightFrame& lights, const EnvironmentInput& environment,
                              const LightingConfig& lightingConfig,
                              const VirtualSurfaceConfig& virtualConfig) {
    if (!m_bloomBlurShader || !m_bloomCompositeShader || !EnsureBloomTargets()) {
        return false;
    }
    IDirect3DSurface9* originalTarget = nullptr;
    if (FAILED(m_device->GetRenderTarget(0, &originalTarget)) || !originalTarget) {
        return false;
    }
    IDirect3DSurface9* originalDepth = nullptr;
    m_device->GetDepthStencilSurface(&originalDepth);
    D3DVIEWPORT9 originalViewport{};
    if (FAILED(m_device->GetViewport(&originalViewport))) {
        originalTarget->Release();
        return false;
    }

    D3DContext::StateGuard guard(D3DContext::Instance());
    if (!guard.Capture()) {
        if (originalDepth) {
            originalDepth->Release();
        }
        originalTarget->Release();
        return false;
    }

    const D3DVIEWPORT9 bloomViewport{0, 0, static_cast<DWORD>(m_bloomWidth),
                                     static_cast<DWORD>(m_bloomHeight), 0.0f, 1.0f};
    bool success = false;
    do {
        m_device->SetRenderTarget(0, m_bloomSourceSurface);
        m_device->SetDepthStencilSurface(nullptr);
        m_device->SetViewport(&bloomViewport);
        m_device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        m_device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        m_device->SetRenderState(D3DRS_ZENABLE, FALSE);
        m_device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(0, 0, 0, 0), 1.0f, 0);

        if (!RenderInternal(texture, material, vertices, numVertices, indices, numIndices,
                            primitiveType, camera, lights, environment, lightingConfig,
                            virtualConfig, 18, false, true)) {
            break;
        }

        m_device->SetRenderTarget(0, m_bloomScratchSurface);
        m_device->SetViewport(&bloomViewport);
        if (!DrawBloomFullscreen(m_bloomBlurShader, m_bloomSource, 1.0f, 0.0f,
                                 material.bloomRadius, false)) {
            break;
        }
        m_device->SetRenderTarget(0, m_bloomSourceSurface);
        m_device->SetViewport(&bloomViewport);
        if (!DrawBloomFullscreen(m_bloomBlurShader, m_bloomScratch, 0.0f, 1.0f,
                                 material.bloomRadius, false)) {
            break;
        }

        m_device->SetRenderTarget(0, originalTarget);
        if (originalDepth) {
            m_device->SetDepthStencilSurface(originalDepth);
        } else {
            m_device->SetDepthStencilSurface(nullptr);
        }
        m_device->SetViewport(&originalViewport);
        if (!DrawBloomFullscreen(m_bloomCompositeShader, m_bloomSource, 0.0f, 0.0f, 0.0f,
                                 true)) {
            break;
        }
        success = true;
    } while (false);

    m_device->SetRenderTarget(0, originalTarget);
    if (originalDepth) {
        m_device->SetDepthStencilSurface(originalDepth);
        originalDepth->Release();
    } else {
        m_device->SetDepthStencilSurface(nullptr);
    }
    m_device->SetViewport(&originalViewport);
    guard.Restore();
    originalTarget->Release();
    return success;
}

bool PbrRenderer::RenderGlassPass(const TxdRegistry::TextureInfo& texture,
                                  const MaterialDefinition& material, RwIm2DVertex* vertices,
                                  int numVertices, const unsigned short* indices, int numIndices,
                                  int primitiveType, const CameraFrame& camera,
                                  const LightFrame& lights, const EnvironmentInput& environment,
                                  const LightingConfig& lightingConfig,
                                  const VirtualSurfaceConfig& virtualConfig,
                                  int viewModeOverride, bool premultipliedOverlay) {
    if (m_disabled || !m_device || !m_glassPixelShader ||
        (!texture.texture && !texture.d3dTexture) || !vertices || numVertices <= 0 ||
        !material.glassEnabled) {
        return false;
    }

    PbrMaterialCache::Acquired maps;
    if (!m_materialCache.Acquire(material, maps) || !maps.hasGlassColor ||
        !maps.hasGlassMaterial || !maps.hasGlassNormal) {
        return false;
    }

    const int mode = viewModeOverride >= 0
        ? viewModeOverride
        : static_cast<int>(m_debugViewMode);
    const bool refractionActive =
        material.refractionEnabled && m_sceneColorValid && m_sceneColor &&
        maps.hasRefractionNormal;
    // Mode 37 is the glass background pass and needs refraction. Mode 38 is
    // the additive glass-specular pass and must also work without refraction.
    // Glass debug modes 26..36 do not require refraction.
    const bool requiresRefraction =
        (mode == static_cast<int>(DebugViewMode::Full) || mode == 37);
    if (requiresRefraction && !refractionActive) {
        return false;
    }

    D3DPRIMITIVETYPE d3dPrimitive = D3DPT_TRIANGLELIST;
    int primitiveCount = 0;
    if (indices) {
        d3dPrimitive = D3DPT_TRIANGLELIST;
        primitiveCount = numIndices / 3;
    } else if (!ToD3DPrimitive(primitiveType, d3dPrimitive, numVertices, primitiveCount)) {
        return false;
    }

    PbrConstants constants{};
    if (!BuildConstants(material, maps, camera, lights, environment, lightingConfig,
                        virtualConfig, &constants, viewModeOverride, false, true)) {
        return false;
    }

    D3DContext::StateGuard stateGuard(D3DContext::Instance());
    if (!stateGuard.Capture()) {
        return false;
    }

    IDirect3DBaseTexture9* baseD3DTexture = nullptr;
    bool success = false;
    do {
        m_device->GetTexture(0, &baseD3DTexture);
        if (texture.texture) {
            RwD3D9SetTexture(texture.texture, 0);
        } else {
            m_device->SetTexture(0, texture.d3dTexture);
        }
        const bool useFixedCubemap =
            material.glassReflectionEnabled && material.glassCubemapReflectionEnabled &&
            maps.hasGlassFixedCubemap && maps.glassFixedCubemap;
        m_device->SetTexture(6, useFixedCubemap ? maps.glassFixedCubemap : nullptr);
        if (environment.reflectionTexture) {
            RwD3D9SetTexture(environment.reflectionTexture, 15);
        } else {
            m_device->SetTexture(15, nullptr);
        }
        m_device->SetTexture(8, maps.refractionNormal);
        m_device->SetTexture(9, maps.refractionMask);
        m_device->SetTexture(10, m_sceneColor);
        m_device->SetTexture(11, (m_worldColorValid && m_worldColor) ? m_worldColor : nullptr);
        m_device->SetTexture(12, maps.glassColor);
        m_device->SetTexture(13, maps.glassMaterial);
        m_device->SetTexture(14, maps.glassNormal);

        m_device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(6, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(8, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(9, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(10, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(11, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(12, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(13, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(14, D3DSAMP_SRGBTEXTURE, FALSE);
        m_device->SetSamplerState(15, D3DSAMP_SRGBTEXTURE, FALSE);
        const DWORD stages[] = {6, 8, 9, 10, 11, 12, 13, 14, 15};
        for (DWORD stage : stages) {
            SetSampler(m_device, stage);
        }

        m_device->SetVertexShader(nullptr);
        m_device->SetPixelShader(
            (IsGlassLightDebugMode(static_cast<DebugViewMode>(mode)) && m_glassDebugShader)
                ? m_glassDebugShader
                : m_glassPixelShader);
        m_device->SetFVF(kUiFvf);
        m_device->SetRenderState(D3DRS_LIGHTING, FALSE);
        m_device->SetRenderState(D3DRS_FOGENABLE, FALSE);
        m_device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        m_device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
        m_device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        m_device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        m_device->SetRenderState(
            D3DRS_SRCBLEND, premultipliedOverlay ? D3DBLEND_ONE : D3DBLEND_SRCALPHA);
        m_device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        m_device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        if (FAILED(m_device->SetPixelShaderConstantF(
                0, reinterpret_cast<const float*>(&constants),
                sizeof(PbrConstants) / 16))) {
            break;
        }

        HRESULT drawResult = E_FAIL;
        if (indices) {
            drawResult = m_device->DrawIndexedPrimitiveUP(
                D3DPT_TRIANGLELIST, 0, static_cast<UINT>(numVertices),
                static_cast<UINT>(primitiveCount), indices, D3DFMT_INDEX16, vertices,
                sizeof(RwIm2DVertex));
        } else {
            drawResult = m_device->DrawPrimitiveUP(d3dPrimitive,
                                                   static_cast<UINT>(primitiveCount), vertices,
                                                   sizeof(RwIm2DVertex));
        }
        if (FAILED(drawResult)) {
            break;
        }
        success = true;
    } while (false);

    stateGuard.Restore();
    if (baseD3DTexture) {
        m_device->SetTexture(0, baseD3DTexture);
        baseD3DTexture->Release();
        baseD3DTexture = nullptr;
    }
    if (!success) {
        Log::Error("glass pass draw failed; using standard UI PBR path");
    }
    return success;
}

bool PbrRenderer::BuildConstants(const MaterialDefinition& material,
                                 const PbrMaterialCache::Acquired& maps,
                                 const CameraFrame& camera, const LightFrame& lights,
                                 const EnvironmentInput& environment,
                                 const LightingConfig& lightingConfig,
                                 const VirtualSurfaceConfig& virtualConfig,
                                 void* outConstants, int viewModeOverride,
                                 bool disableRefraction, bool glassPass) const {
    if (!outConstants) {
        return false;
    }
    auto& constants = *static_cast<PbrConstants*>(outConstants);

    constants.cameraPosition = MakeFloat4(camera.position, 1.0f);
    constants.cameraRight = MakeFloat4(camera.right, 0.0f);
    constants.cameraUp = MakeFloat4(camera.up, 0.0f);
    constants.cameraForward = MakeFloat4(camera.forward, 0.0f);
    const float width = static_cast<float>(std::max(camera.viewportWidth, 1));
    const float height = static_cast<float>(std::max(camera.viewportHeight, 1));
    constants.viewport = MakeFloat4(width, height, 1.0f / width, 1.0f / height);
    constants.virtualParams =
        MakeFloat4(virtualConfig.distance, camera.tanHalfFovX, camera.tanHalfFovY,
                   virtualConfig.useCameraFacingPlane ? 1.0f : 0.0f);

    constants.material0 =
        MakeFloat4(material.roughness, material.metallic, material.normalStrength,
                   material.baseColorMultiplier);
    constants.material1 =
        MakeFloat4(material.aoMultiplier, material.ao, material.roughnessMultiplier,
                   material.metallicMultiplier);
    constants.materialFlags =
        MakeFloat4(maps.hasNormal ? 1.0f : 0.0f, maps.hasRoughness ? 1.0f : 0.0f,
                   maps.hasMetallic ? 1.0f : 0.0f, maps.hasAO ? 1.0f : 0.0f);
    const bool environmentReflectionEnabled =
        glassPass ? material.glassReflectionEnabled : material.reflectionEnabled;
    const bool cubemapReflectionEnabled =
        glassPass ? material.glassCubemapReflectionEnabled
                  : material.cubemapReflectionEnabled;
    const bool hasFixedCubemap =
        glassPass ? maps.hasGlassFixedCubemap : maps.hasFixedCubemap;
    const bool useFixedCubemap =
        environmentReflectionEnabled && cubemapReflectionEnabled && hasFixedCubemap;
    const bool useRealtimeEnvironment =
        environmentReflectionEnabled && !useFixedCubemap && environment.valid;
    const bool useEnvironment = useFixedCubemap || useRealtimeEnvironment;
    const bool reflectionEnabled = environmentReflectionEnabled;
    constants.glassPBRParams2.z = reflectionEnabled ? 1.0f : 0.0f;
    const int viewMode = viewModeOverride >= 0
        ? viewModeOverride
        : static_cast<int>(m_debugViewMode);
    float specularAAStrength = material.specularAAStrength;
    if (viewMode == static_cast<int>(DebugViewMode::PBRLightSpecularBeforeAA)) {
        specularAAStrength = 0.0f;
    }
    constants.materialFlags2 =
        MakeFloat4(material.sunlightRimlight ? 1.0f : 0.0f,
                   environment.valid ? 1.0f : 0.0f, lightingConfig.gamma,
                   specularAAStrength);
    constants.debugParams = MakeFloat4(static_cast<float>(viewMode), 0.0f, 0.0f, 0.0f);
    const bool rimEnabled =
        material.rimEnabled && material.rimLight && material.rimIntensity > 0.0f;
    const bool directionalRimEnabled =
        material.rimEnabled && material.directionalRimLight;
    constants.rimParams = MakeFloat4(rimEnabled ? material.rimIntensity : 0.0f,
                                     std::max(material.rimExponent, 0.01f),
                                     rimEnabled ? 1.0f : 0.0f,
                                     (rimEnabled || directionalRimEnabled) &&
                                             maps.hasRimLightMask
                                         ? 1.0f
                                         : 0.0f);
    constants.dirRimA = MakeFloat4(material.directionalMinWidth,
                                   material.directionalMaxWidth,
                                   material.directionalWidthCurve,
                                   directionalRimEnabled ? 1.0f : 0.0f);
    constants.dirRimB = MakeFloat4(material.directionalMinIntensity,
                                   material.directionalMaxIntensity,
                                   material.directionalIntensityCurve,
                                   maps.hasRimSdf ? 1.0f : 0.0f);
    constants.rimSdfParams =
        MakeFloat4(std::max(material.rimSdfRange, 1.0f), 0.0f, 0.0f, 0.0f);
    constants.bloomParams =
        MakeFloat4(material.bloomEnabled ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
    constants.bloomDirA =
        MakeFloat4(material.bloomMinIntensity, material.bloomMaxIntensity,
                   material.bloomIntensityCurve, material.bloomEnabled ? 1.0f : 0.0f);
    constants.bloomDirB =
        MakeFloat4(material.bloomMinSaturation, material.bloomMaxSaturation,
                   material.bloomSaturationCurve, 0.0f);
    constants.reflectionParams =
        MakeFloat4(reflectionEnabled ? 1.0f : 0.0f, environment.valid ? 1.0f : 0.0f,
                   useEnvironment ? 1.0f : 0.0f, useFixedCubemap ? 1.0f : 0.0f);
    constants.lightCounts =
        MakeFloat4(static_cast<float>(lights.vehicleCount),
                   static_cast<float>(lights.searchlightCount),
                   static_cast<float>(lights.sunDirectionalCount),
                   static_cast<float>(lights.spotCount));
    constants.ambientParams =
        MakeFloat4(lights.ambientEnabled ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
    const bool glassEnabled =
        material.glassEnabled && maps.hasGlassColor && maps.hasGlassMaterial &&
        maps.hasGlassNormal;
    const bool glassRefractionActive =
        glassEnabled && material.refractionEnabled && m_sceneColorValid && m_sceneColor &&
        maps.hasRefractionNormal;
    constants.glassParams =
        MakeFloat4(glassEnabled ? 1.0f : 0.0f,
                   std::clamp(material.glassNormalStrength, 0.0f, 8.0f),
                   glassRefractionActive ? 1.0f : 0.0f,
                   (glassEnabled && material.glassRefractUI) ? 1.0f : 0.0f);
    constants.reflectionIntensityParams =
        MakeFloat4(std::max(material.reflectionIntensity, 0.0f),
                   std::max(material.glassReflectionIntensity, 0.0f), 0.0f, 0.0f);
    constants.brightnessParams =
        MakeFloat4(std::max(material.brightnessMultiplier, 0.0f), 0.0f, 0.0f, 0.0f);
    constants.glassPBRParams =
        MakeFloat4(material.glassMetallicMultiplier, material.glassRoughnessMultiplier,
                   material.glassAOMultiplier, material.glassBaseColorMultiplier);
    constants.glassPBRParams2 =
        MakeFloat4(material.glassSpecularAAStrength,
                   std::max(material.glassBrightnessMultiplier, 0.0f),
                   material.glassReflectionEnabled ? 1.0f : 0.0f,
                   (m_worldColorValid && m_worldColor) ? 1.0f : 0.0f);
    constants.dirRimC = MakeFloat4(material.directionalMinSaturation,
                                   material.directionalMaxSaturation,
                                   material.directionalSaturationCurve, 0.0f);
    const bool refractionEnabled =
        !disableRefraction && material.refractionEnabled && m_sceneColorValid &&
        m_sceneColor && maps.hasRefractionNormal;
    constants.refractionParams =
        MakeFloat4(material.refractionStrength, 1.0f,
                   refractionEnabled ? 1.0f : 0.0f,
                   maps.hasSeparateRefractionMask ? 1.0f : 0.0f);
    constants.sceneSize =
        MakeFloat4(static_cast<float>(std::max(m_sceneColorWidth, 1)),
                   static_cast<float>(std::max(m_sceneColorHeight, 1)),
                   1.0f / static_cast<float>(std::max(m_sceneColorWidth, 1)),
                   1.0f / static_cast<float>(std::max(m_sceneColorHeight, 1)));

    constants.sunDirection = MakeFloat4(lights.sunDirection, lights.sunIntensity);
    constants.sunColor = MakeFloat4(lights.sunColor, lights.ambientIntensity);
    constants.ambientColor = MakeFloat4(lights.ambient, environment.intensity);
    const int environmentMipCount = useFixedCubemap
        ? std::max(glassPass ? maps.glassFixedCubemapMipCount : maps.fixedCubemapMipCount, 1)
        : std::max(environment.mipCount, 1);
    const bool environmentPrefiltered = useFixedCubemap ? true : environment.prefiltered;
    constants.counts = MakeFloat4(static_cast<float>(lights.pointCount),
                                  static_cast<float>(lights.spotCount),
                                  static_cast<float>(environmentMipCount),
                                  environmentPrefiltered ? 1.0f : 0.0f);

    for (int i = 0; i < 9; ++i) {
        constants.sh[i] = MakeFloat4(environment.sh.coefficients[static_cast<std::size_t>(i)]);
    }

    for (int i = 0; i < lights.pointCount && i < kMaxPointLights; ++i) {
        const auto& point = lights.points[static_cast<std::size_t>(i)];
        constants.pointPosRange[i] = MakeFloat4(point.position, point.range);
        constants.pointColor[i] = MakeFloat4(point.color, point.intensity);
    }

    for (int i = 0; i < lights.spotCount && i < 12; ++i) {
        const auto& spot = lights.spots[static_cast<std::size_t>(i)];
        constants.spotPosRange[i] = MakeFloat4(spot.position, spot.range);
        constants.spotDirCosOuter[i] = MakeFloat4(spot.direction, spot.cosOuter);
        constants.spotColor[i] = MakeFloat4(spot.color, spot.intensity);
        constants.spotCosInner[i] = MakeFloat4(spot.cosInner, 0.0f, 0.0f, 0.0f);
    }

    const bool glowAvailable = material.glowEnabled && maps.hasGlowMap;
    float glowTimeFactor = 1.0f;
    if (glowAvailable && material.glowTimeEnabled) {
        glowTimeFactor = EvaluateGlowTimeFactor(
            CurrentGameHour(), material.glowStartTime, material.glowFullTime,
            material.glowFadeStartTime, material.glowEndTime);
    }
    const float glowFactor = glowAvailable ? material.glowMultiplier * glowTimeFactor : 0.0f;
    constants.glowParams =
        MakeFloat4(glowFactor, material.glowExposure, material.glowToneMappingExposure,
                   glowAvailable ? 1.0f : 0.0f);

    return true;
}

} // namespace uipbr
