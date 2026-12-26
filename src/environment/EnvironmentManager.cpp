#include "environment/EnvironmentManager.h"

#include "common/Log.h"
#include "graphics/D3DContext.h"
#include "ui/Im2DHook.h"

#include <CColourSet.h>
#include <CEntity.h>
#include <CRenderer.h>
#include <CScene.h>
#include <CTimeCycle.h>
#include <RenderWare.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace uipbr {
namespace {

constexpr std::uint32_t kCaptureSphereRadius = 60;

struct SavedRwState {
    RwRenderState state = rwRENDERSTATENARENDERSTATE;
    bool isPointer = false;
    bool captured = false;
    RwRaster* raster = nullptr;
    RwUInt32 value = 0;
};

constexpr RwRenderState kSavedRwStates[] = {
    rwRENDERSTATETEXTURERASTER,
    rwRENDERSTATETEXTUREADDRESS,
    rwRENDERSTATETEXTUREADDRESSU,
    rwRENDERSTATETEXTUREADDRESSV,
    rwRENDERSTATEZTESTENABLE,
    rwRENDERSTATEZWRITEENABLE,
    rwRENDERSTATESHADEMODE,
    rwRENDERSTATESRCBLEND,
    rwRENDERSTATEDESTBLEND,
    rwRENDERSTATEVERTEXALPHAENABLE,
    rwRENDERSTATEFOGENABLE,
    rwRENDERSTATEFOGCOLOR,
    rwRENDERSTATECULLMODE,
};

void SaveRwStates(SavedRwState (&states)[std::size(kSavedRwStates)]) {
    for (std::size_t i = 0; i < std::size(kSavedRwStates); ++i) {
        states[i].state = kSavedRwStates[i];
        states[i].isPointer = kSavedRwStates[i] == rwRENDERSTATETEXTURERASTER;
        if (states[i].isPointer) {
            RwRaster* raster = nullptr;
            states[i].captured = RwRenderStateGet(states[i].state, &raster) != FALSE;
            states[i].raster = raster;
        } else {
            RwUInt32 value = 0;
            states[i].captured = RwRenderStateGet(states[i].state, &value) != FALSE;
            states[i].value = value;
        }
    }
}

void RestoreRwStates(const SavedRwState (&states)[std::size(kSavedRwStates)]) {
    for (const auto& state : states) {
        if (!state.captured) {
            continue;
        }
        if (state.isPointer) {
            RwRenderStateSet(state.state, state.raster);
        } else {
            RwRenderStateSet(
                state.state,
                reinterpret_cast<void*>(static_cast<std::uintptr_t>(state.value)));
        }
    }
}

// The original capture path could leave one camera active after a failed face.
// Keep the begin/end pair inside a deliberately small SEH boundary.
bool PrepareReflectionSceneSEH(RwCamera* camera, RwRGBA& clearColor) {
    __try {
        RwCameraClear(camera, &clearColor, rwCAMERACLEARIMAGE | rwCAMERACLEARZ);
        CRenderer::ConstructRenderList();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log::Error("skygfx reflection capture: ConstructRenderList raised an exception");
        return false;
    }
}

bool RenderReflectionSceneSEH(RwCamera* camera) {
    bool begun = false;
    __try {
        if (!RwCameraBeginUpdate(camera)) {
            return false;
        }
        begun = true;
        RwRenderStateSet(rwRENDERSTATEFOGENABLE, reinterpret_cast<void*>(FALSE));
        CRenderer::RenderRoads();
        CRenderer::RenderEverythingBarRoads();
        RwCameraEndUpdate(camera);
        begun = false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log::Error("skygfx reflection capture: world render raised an exception");
        if (begun) {
            RwCameraEndUpdate(camera);
        }
        return false;
    }
}

} // namespace

bool EnvironmentManager::Initialize(IDirect3DDevice9* device, const CubemapConfig& config) {
    Shutdown();
    if (!device) {
        return false;
    }
    (void)config;
    m_device = device;
    m_input.reflectionTexture = nullptr;
    m_input.mipCount = 1;
    m_input.valid = false;
    m_input.prefiltered = false;
    m_input.source = EnvironmentSource::None;
    m_input.intensity = 1.0f;
    m_input.sh = {};
    return true;
}

void EnvironmentManager::Shutdown() {
    ReleaseTarget();
    m_device = nullptr;
    m_input = {};
    m_successfulUpdates = 0;
    m_failedUpdates = 0;
    m_loggedFailure = false;
    m_realtimeEnabled = false;
}

void EnvironmentManager::OnDeviceLost() {
    ReleaseTarget();
    m_input = {};
    m_device = nullptr;
}

bool EnvironmentManager::OnDeviceReset(IDirect3DDevice9* device, const CubemapConfig& config) {
    return Initialize(device, config);
}

void EnvironmentManager::SetRealtimeEnabled(bool enabled) {
    m_realtimeEnabled = enabled;
    if (!enabled) {
        ReleaseTarget();
        m_input.reflectionTexture = nullptr;
        m_input.valid = false;
        m_input.source = EnvironmentSource::None;
    }
}

bool EnvironmentManager::EnsureTarget(IDirect3DDevice9* device, int size, std::string& error) {
    if (size < 64 || size > 2048) {
        error = "invalid skygfx reflection size";
        return false;
    }
    if (m_reflectionTexture && m_colorRaster && m_depthRaster && m_size == size) {
        return true;
    }
    ReleaseTarget();

    // Match skygfx's MakeEnvmapRasters: one square camera-texture raster and
    // one Z-buffer. No six-face CPU readback or cubemap upload is performed.
    m_colorRaster = RwRasterCreate(size, size, 0, rwRASTERTYPECAMERATEXTURE);
    m_depthRaster = RwRasterCreate(size, size, 0, rwRASTERTYPEZBUFFER);
    if (!m_colorRaster || !m_depthRaster) {
        error = "failed to create skygfx reflection raster";
        ReleaseTarget();
        return false;
    }
    m_reflectionTexture = RwTextureCreate(m_colorRaster);
    if (!m_reflectionTexture) {
        error = "failed to create skygfx reflection texture";
        ReleaseTarget();
        return false;
    }
    RwTextureSetFilterMode(m_reflectionTexture, rwFILTERLINEAR);
    RwTextureSetAddressing(m_reflectionTexture, rwTEXTUREADDRESSCLAMP);
    m_size = size;
    (void)device;
    Log::Info("skygfx-style reflection target created: %dx%d (2D sphere map)", size, size);
    return true;
}

void EnvironmentManager::ReleaseTarget() {
    if (m_reflectionTexture) {
        // RwTextureDestroy owns its camera-texture raster.
        RwTextureDestroy(m_reflectionTexture);
        m_reflectionTexture = nullptr;
        m_colorRaster = nullptr;
    } else if (m_colorRaster) {
        RwRasterDestroy(m_colorRaster);
        m_colorRaster = nullptr;
    }
    if (m_depthRaster) {
        RwRasterDestroy(m_depthRaster);
        m_depthRaster = nullptr;
    }
    m_size = 0;
}

bool EnvironmentManager::Capture(IDirect3DDevice9* device, const CubemapConfig& config,
                                std::string& error) {
    RwCamera* camera = Scene.m_pCamera;
    if (!camera) {
        error = "game camera is unavailable";
        return false;
    }
    if (RwCameraGetCurrentCamera() != nullptr) {
        error = "another RenderWare camera is active";
        return false;
    }
    if (!EnsureTarget(device, config.resolution, error)) {
        return false;
    }

    const float captureDistance = std::clamp(config.captureDistance, 0.1f, 10.0f);
    const float farClip = static_cast<float>(kCaptureSphereRadius) * captureDistance;
    const float fogDistance = farClip * 0.75f;

    RwRaster* savedRaster = RwCameraGetRaster(camera);
    RwRaster* savedZRaster = RwCameraGetZRaster(camera);
    const float savedFarClip = RwCameraGetFarClipPlane(camera);
    const float savedFogDistance = RwCameraGetFogDistance(camera);

    IDirect3DSurface9* savedTarget = nullptr;
    IDirect3DSurface9* savedDepth = nullptr;
    D3DVIEWPORT9 savedViewport{};
    device->GetRenderTarget(0, &savedTarget);
    device->GetDepthStencilSurface(&savedDepth);
    device->GetViewport(&savedViewport);

    D3DContext::StateGuard stateGuard(D3DContext::Instance());
    if (!stateGuard.Capture()) {
        if (savedTarget) savedTarget->Release();
        if (savedDepth) savedDepth->Release();
        error = "failed to capture D3D state for skygfx reflection";
        return false;
    }

    SavedRwState savedRwStates[std::size(kSavedRwStates)]{};
    SaveRwStates(savedRwStates);

    const CColourSet& colours = CTimeCycle::m_CurrentColours;
    RwRGBA clearColor{
        static_cast<RwUInt8>(colours.m_nSkyTopRed),
        static_cast<RwUInt8>(colours.m_nSkyTopGreen),
        static_cast<RwUInt8>(colours.m_nSkyTopBlue),
        255};
    // skygfx's Env vehicle pipeline blends a little white into the sky color.
    clearColor.red = static_cast<RwUInt8>(clearColor.red * 0.7f + 255.0f * 0.3f);
    clearColor.green = static_cast<RwUInt8>(clearColor.green * 0.7f + 255.0f * 0.3f);
    clearColor.blue = static_cast<RwUInt8>(clearColor.blue * 0.7f + 255.0f * 0.3f);

    RwCameraSetRaster(camera, m_colorRaster);
    RwCameraSetZRaster(camera, m_depthRaster);
    RwCameraSetFarClipPlane(camera, farClip);
    RwCameraSetFogDistance(camera, fogDistance);

    std::vector<CEntity*> savedVisibleEntities;
    bool success = false;
    Im2DHook::SetCaptureActive(true);
    if (PrepareReflectionSceneSEH(camera, clearColor)) {
        const unsigned int count = CRenderer::ms_nNoOfVisibleEntities;
        savedVisibleEntities.reserve(count);
        for (unsigned int i = 0; i < count; ++i) {
            savedVisibleEntities.push_back(CRenderer::ms_aVisibleEntityPtrs[i]);
        }

        // Match skygfx's reflection scene: buildings/static world only. Peds and
        // vehicles remain in the main scene, not in the environment map.
        unsigned int write = 0;
        for (unsigned int i = 0; i < count; ++i) {
            CEntity* entity = CRenderer::ms_aVisibleEntityPtrs[i];
            if (!entity) {
                continue;
            }
            if (entity->m_nType == ENTITY_TYPE_PED ||
                entity->m_nType == ENTITY_TYPE_VEHICLE) {
                continue;
            }
            CRenderer::ms_aVisibleEntityPtrs[write++] = entity;
        }
        CRenderer::ms_nNoOfVisibleEntities = write;

        success = RenderReflectionSceneSEH(camera);
    } else {
        error = "skygfx reflection scene build failed";
    }
    Im2DHook::SetCaptureActive(false);

    for (unsigned int i = 0; i < savedVisibleEntities.size(); ++i) {
        CRenderer::ms_aVisibleEntityPtrs[i] = savedVisibleEntities[i];
    }
    CRenderer::ms_nNoOfVisibleEntities =
        static_cast<unsigned int>(savedVisibleEntities.size());

    RwCameraSetRaster(camera, savedRaster);
    RwCameraSetZRaster(camera, savedZRaster);
    RwCameraSetFarClipPlane(camera, savedFarClip);
    RwCameraSetFogDistance(camera, savedFogDistance);

    stateGuard.Restore();
    if (savedTarget) {
        device->SetRenderTarget(0, savedTarget);
        savedTarget->Release();
    }
    if (savedDepth) {
        device->SetDepthStencilSurface(savedDepth);
        savedDepth->Release();
    }
    device->SetViewport(&savedViewport);
    RestoreRwStates(savedRwStates);

    if (!success) {
        return false;
    }
    return true;
}

void EnvironmentManager::Update(IDirect3DDevice9* device, const CameraFrame& camera,
                                const CubemapConfig& config, std::uint64_t frameNumber) {
    (void)camera;
    (void)frameNumber;
    if (!device || !m_device || !m_realtimeEnabled) {
        return;
    }

    std::string error;
    const ULONGLONG start = GetTickCount64();
    const bool ok = Capture(device, config, error);
    const ULONGLONG elapsed = GetTickCount64() - start;

    if (ok) {
        m_input.reflectionTexture = m_reflectionTexture;
        m_input.mipCount = 1;
        m_input.valid = true;
        m_input.prefiltered = false;
        m_input.source = EnvironmentSource::Skygfx;
        m_input.intensity = 1.0f;
        ++m_successfulUpdates;
        m_loggedFailure = false;
        if (m_successfulUpdates == 1) {
            Log::Info("first skygfx reflection capture in %llu ms (%dx%d)",
                      static_cast<unsigned long long>(elapsed), m_size, m_size);
        } else {
            Log::Debug("skygfx reflection capture in %llu ms (ok=%u failed=%u)",
                       static_cast<unsigned long long>(elapsed), m_successfulUpdates,
                       m_failedUpdates);
        }
    } else {
        ++m_failedUpdates;
        if (!m_loggedFailure && m_failedUpdates <= 3) {
            m_loggedFailure = true;
            Log::Warning("skygfx reflection capture failed: %s", error.c_str());
        }
        // Keep the last valid texture; the shader falls back to ambient only
        // until the first successful capture.
    }
}

} // namespace uipbr
