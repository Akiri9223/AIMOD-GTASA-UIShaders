#include "plugin/UIPBRPlugin.h"

#include "common/Log.h"
#include "common/StringUtil.h"
#include "graphics/D3DContext.h"
#include "runtime/TextureIdentity.h"
#include "runtime/UiDetection.h"
#include "ui/TxdRegistry.h"

#include "plugin.h"
#include <safetyhook.hpp>

#include <CScene.h>
#include <CLoadingScreen.h>
#include <CGenericGameStorage.h>
#include <CStreaming.h>
#include <CClock.h>
#include <CMenuManager.h>
#include <CPointLights.h>
#include <CTimer.h>
#include <CTimeCycle.h>
#include <CWeather.h>
#include <common.h>
#include <RenderWare.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace uipbr {
namespace {

Vec3 ToVec3(const RwV3d& value) {
    return {value.x, value.y, value.z};
}

bool IsProperShadersLoaded() {
    // Proper Shaders is loaded as an ASI by the modloader. Its deferred-light
    // path changes the post-RenderScene CPointLights view; the compatibility
    // snapshot below is only selected when it is present.
    return GetModuleHandleA("ProperShaders.asi") != nullptr ||
           GetModuleHandleA("ProperShaders") != nullptr;
}

Vec3 Normalize(const Vec3& value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length < 1e-6f) {
        return {};
    }
    return {value.x / length, value.y / length, value.z / length};
}

// IDirect3DDevice9 vtable: Present is index 17. The hook runs after GTA has
// ended its scene/camera (Present is called at the end of the frame) but before
// the swap-chain present. It is retained as a controlled path; realtime
// reflection capture runs in OnGameProcess before the main scene render.
constexpr int kPresentVtableIndex = 17;
safetyhook::InlineHook g_presentHook;

HRESULT STDMETHODCALLTYPE HookPresent(IDirect3DDevice9* device, const RECT* sourceRect,
                                      const RECT* destRect, HWND destWindow,
                                      const RGNDATA* dirtyRegion) {
    // Present is kept only as a disabled/controlled path. The current realtime
    // reflection capture runs from gameProcessEvent through EnvironmentManager.
    if (!Im2DHook::CaptureActive() && device == D3DContext::Instance().Device()) {
        Plugin::Instance().OnPresent();
    }
    return g_presentHook.stdcall<HRESULT>(device, sourceRect, destRect, destWindow, dirtyRegion);
}

// CPointLights::AddLight is called while the game builds its per-frame lights.
// The array is reset next frame, so retain the accepted entries until the
// Present hook consumes them. This is the reliable snapshot even when the
// game clears NumLights before the UI draw.
constexpr std::uintptr_t kPointLightsAddLight = 0x7000E0;
safetyhook::InlineHook g_addLightHook;
std::array<CPointLight, 32> g_shadowLights{};
unsigned int g_shadowLightCount = 0;

void __cdecl HookAddLight(unsigned char lightType, CVector position, CVector direction,
                          float radius, float red, float green, float blue,
                          unsigned char fogType, bool generateExtraShadows,
                          CEntity* entityAffected) {
    // A capture pass must not add its temporary lights to the game's current
    // frame light list.
    if (Im2DHook::CaptureActive()) {
        return;
    }
    const unsigned int before = CPointLights::NumLights;
    g_addLightHook.ccall<void>(lightType, position, direction, radius, red, green, blue, fogType,
                               generateExtraShadows, entityAffected);
    const unsigned int after = CPointLights::NumLights;
    if (after > before && after > 0 && CPointLights::aLights &&
        g_shadowLightCount < g_shadowLights.size()) {
        g_shadowLights[g_shadowLightCount++] = CPointLights::aLights[after - 1];
    }
}

} // namespace

Plugin& Plugin::Instance() {
    static Plugin plugin;
    return plugin;
}

void Plugin::EarlyInstall() {
    if (m_earlyInstalled) {
        return;
    }
    m_earlyInstalled = true;
    m_hook = &Im2DHook::Instance();

    char earlyGameDirectory[MAX_PATH]{};
    plugin::paths::GetGameDirPathA(earlyGameDirectory);
    TextureIdentityRegistry::Instance().SetGameDirectory(earlyGameDirectory);

    // CTxdStore names must be observed before HUD/font TXDs are loaded. This is
    // why the hooks are installed from DllMain rather than from initRwEvent.
    m_txdHooksInstalled = TxdRegistry::Instance().InstallHooks();
    m_identityHooksInstalled = TextureIdentityRegistry::Instance().InstallHooks();

    plugin::Events::initRwEvent.after += [this]() { OnInitRw(); };
    plugin::Events::initGameEvent.after += [this]() { OnInitGame(); };
    plugin::Events::gameProcessEvent.after += [this]() { OnGameProcess(); };
    plugin::Events::renderSceneEvent.after += [this]() { OnRenderScene(); };
    plugin::Events::drawingEvent.before += [this]() { OnDrawing(); };
    plugin::Events::d3dLostEvent.before += [this]() { OnDeviceLost(); };
    plugin::Events::d3dResetEvent.after += [this]() { OnDeviceReset(); };
    plugin::Events::shutdownRwEvent.before += [this]() { Shutdown(); };
}

void Plugin::OnInitRw() {
    if (m_initialized) {
        return;
    }

    char gameDirectory[MAX_PATH]{};
    plugin::paths::GetGameDirPathA(gameDirectory);
    m_config = AppConfig::Load(gameDirectory);

    if (!Log::Initialize(m_config.logPath, m_config.general.debugMode)) {
        return;
    }

    Log::Info("UIShaders loading; game dir=%s", gameDirectory);
    Log::Info("target: GTA San Andreas 1.0 US, RenderWare 3.6, D3D9, ps_3_0");
    TextureIdentityRegistry::Instance().SetGameDirectory(gameDirectory);
    TextureIdentityRegistry::Instance().Configure(m_config.ui);
    if (m_config.ui.textureIdentity) {
        if (!m_identityHooksInstalled) {
            m_identityHooksInstalled = TextureIdentityRegistry::Instance().InstallHooks();
        }
        TextureIdentityRegistry::Instance().InstallD3DXHooks();
    } else if (m_identityHooksInstalled) {
        TextureIdentityRegistry::Instance().UninstallHooks();
        m_identityHooksInstalled = false;
    }
    Log::Info("texture identity hooks: %s (D3D9 monitor=%s, contentHash=%s)",
              m_identityHooksInstalled ? "OK" : "FAILED", m_config.ui.monitorD3D9 ? "on" : "off",
              m_config.ui.contentHash ? "on" : "off");
    if (!std::filesystem::exists(m_config.configPath)) {
        if (AppConfig::WriteDefault(m_config.configPath)) {
            Log::Info("created default config at %s", PathToUtf8(m_config.configPath).c_str());
        } else {
            Log::Warning("could not create default config at %s",
                         PathToUtf8(m_config.configPath).c_str());
        }
    }
    for (const auto& warning : m_config.warnings) {
        Log::Warning("%s", warning.c_str());
    }
    Log::Info("config: sunDirectional=%d ambient=%d reflectionCapture=%d "
              "reflectionResolution=%d captureDistance=%.2f view=%s",
              m_config.lighting.enableSunDirectionalLights,
              m_config.lighting.enableAmbientLight,
              m_config.cubemap.enableReflectionCapture ? 1 : 0,
              m_config.cubemap.resolution, m_config.cubemap.captureDistance,
              ToString(m_config.general.debugViewMode));

    if (!m_config.general.enabled) {
        Log::Info("UIShaders disabled by config.ini");
        return;
    }

    if (!m_txdHooksInstalled) {
        m_txdHooksInstalled = TxdRegistry::Instance().InstallHooks();
    }
    Log::Info("TXD hooks: %s", m_txdHooksInstalled ? "OK" : "FAILED");

    if (!D3DContext::Instance().Initialize()) {
        Log::Error("D3D9 initialization failed; PBR disabled");
        return;
    }

    IDirect3DDevice9* device = D3DContext::Instance().Device();
    if (!m_renderer.Initialize(device, m_config.performance.maxTextureCache)) {
        Log::Error("PBR renderer initialization failed; UI will remain original");
        return;
    }
    m_renderer.SetDebugViewMode(m_config.general.debugViewMode);
    // Rim, Bloom and Refraction parameters are now per-material.



    // Keep the AddLight hook disabled in the default path. The Present hook is
    // also disabled; lights are read directly from CPointLights in
    // gameProcessEvent. This removes both runtime hooks from the menu/crash
    // surface. The hook code remains available for a controlled future test.
    m_addLightHookInstalled = false;
    Log::Info("Runtime light hooks: disabled (direct CPointLights read at gameProcess)");
    Log::Info("realtime reflection: skygfx Env-style 2D sphere map, resolution=%d, "
              "captureDistance=%.2f",
              m_config.cubemap.resolution, m_config.cubemap.captureDistance);
    if (!m_environment.Initialize(device, m_config.cubemap)) {
        Log::Warning("environment reflection initialization failed; ambient light only");
    }

    ScanMaterials();

    if (m_hook) {
        if (!m_hook->Install()) {
            Log::Error("Im2D hook installation failed; UI will remain original");
        }
        m_hook->SetDependencies(&m_renderer, &m_materials, &m_lights, &m_environment.GetInput(),
                                &m_config.lighting, &m_config.virtualSurface);
        m_hook->SetUseDefaultMaterial(m_config.ui.useDefaultMaterialIm2D);
    }

    if (!UiDetection::Instance().Initialize(device, m_config.ui, &m_materials) &&
        m_config.ui.monitorD3D9) {
        Log::Warning("D3D9 UI monitor initialization failed; Im2D detection remains active");
    }
    Log::Info("UI runtime: MonitorD3D9=%d MonitorHookMask=0x%04X TextureIdentity=%d "
              "ContentHash=%d Log=%d drawReplacement=directUP:%d,directVB:%d,"
              "defaultMaterial:%d",
              m_config.ui.monitorD3D9 ? 1 : 0, m_config.ui.monitorHookMask,
              m_config.ui.textureIdentity ? 1 : 0, m_config.ui.contentHash ? 1 : 0,
              m_config.ui.log ? 1 : 0, m_config.ui.applyDirect3D ? 1 : 0,
              m_config.ui.applyDirectVertexBuffer ? 1 : 0,
              m_config.ui.useDefaultMaterial ? 1 : 0);

    TxdRegistry::Instance().RefreshLoadedDictionaries();
    Log::Info("TXD runtime cache: %u textures, %u dictionaries",
              TxdRegistry::Instance().TextureCount(), TxdRegistry::Instance().DictionaryCount());
    m_initialized = true;
}

void Plugin::InstallPresentHook(IDirect3DDevice9* device) {
    if (!device || m_presentHookInstalled) {
        return;
    }
    void** vtable = *reinterpret_cast<void***>(device);
    if (!vtable || !vtable[kPresentVtableIndex]) {
        Log::Error("IDirect3DDevice9::Present vtable entry is unavailable");
        return;
    }
    g_presentHook = safetyhook::create_inline(vtable[kPresentVtableIndex],
                                              reinterpret_cast<void*>(&HookPresent));
    m_presentHookInstalled = static_cast<bool>(g_presentHook);
    Log::Info("D3D9 Present hook: %s", m_presentHookInstalled ? "OK" : "FAILED");
}

void Plugin::OnInitGame() {
    if (!m_initialized) {
        // initRwEvent can fire before the D3D device is usable on some
        // installations. Retry once the game has finished initializing.
        OnInitRw();
    }
    if (!m_initialized) {
        return;
    }
    m_gameReady = true;
    m_stableGameplayFrames = 0;
    if (m_config.ui.textureIdentity) {
        TextureIdentityRegistry::Instance().InstallD3DXHooks();
    }
    TxdRegistry::Instance().RefreshLoadedDictionaries();
    if (m_materials.Stats().materials == 0) {
        ScanMaterials();
    }
    UpdateRealtimeReflectionEnabled();
    if (m_hook && !m_hook->Installed()) {
        m_hook->Install();
        m_hook->SetDependencies(&m_renderer, &m_materials, &m_lights, &m_environment.GetInput(),
                                &m_config.lighting, &m_config.virtualSurface);
        m_hook->SetUseDefaultMaterial(m_config.ui.useDefaultMaterialIm2D);
    }
    Log::Info("game initialized; material count=%u, TXD textures=%u",
              m_materials.Stats().materials, TxdRegistry::Instance().TextureCount());
}

void Plugin::ScanMaterials() {
    std::vector<std::string> warnings;
    m_materials.Scan(m_config.materialsDirectory, m_config.performance.maxMaterialCount,
                     m_config.performance.maxTextureCache, warnings);
    for (const auto& warning : warnings) {
        Log::Warning("%s", warning.c_str());
    }
    Log::Info("material scan: %u TXD folders, %u texture folders, %u materials, %u maps, "
              "duplicates=%u",
              m_materials.Stats().txdFolders, m_materials.Stats().textureFolders,
              m_materials.Stats().materials, m_materials.Stats().mapFiles,
              m_materials.Stats().duplicateKeys);
    // Prewarm PBR maps outside every Draw Hook. The draw-time cache lookup must
    // never perform file I/O, especially now that direct D3D9 UP draws may be
    // replaced inside a Draw callback.
    for (const auto& entry : m_materials.All()) {
        const MaterialDefinition& material = entry.second;
        if (material.exclude || !material.pbrEnabled) {
            continue;
        }
        PbrMaterialCache::Acquired maps;
        m_renderer.MaterialCache().Acquire(material, maps);
    }
    if (m_config.ui.useDefaultMaterial || m_config.ui.useDefaultMaterialIm2D) {
        PbrMaterialCache::Acquired maps;
        m_renderer.MaterialCache().Acquire(m_materials.DefaultMaterial(), maps);
    }
    if (m_hook && m_initialized) {
        m_hook->SetDependencies(&m_renderer, &m_materials, &m_lights, &m_environment.GetInput(),
                                &m_config.lighting, &m_config.virtualSurface);
        m_hook->SetUseDefaultMaterial(m_config.ui.useDefaultMaterialIm2D);
    }
    UpdateRealtimeReflectionEnabled();
}

void Plugin::UpdateRealtimeReflectionEnabled() {
    if (!m_config.cubemap.enableReflectionCapture) {
        m_environment.SetRealtimeEnabled(false);
        Log::Info("realtime reflection capture disabled by [Cubemap] "
                  "EnableReflectionCapture=0");
        return;
    }
    bool needsRealtime = false;
    for (const auto& entry : m_materials.All()) {
        const MaterialDefinition& material = entry.second;
        if (material.exclude) {
            continue;
        }
        const bool baseFixedCubemap =
            material.reflectionEnabled && material.cubemapReflectionEnabled &&
            material.hasFixedCubemap;
        const bool glassFixedCubemap =
            material.glassReflectionEnabled && material.glassCubemapReflectionEnabled &&
            material.hasGlassFixedCubemap;
        const bool baseNeedsRealtime =
            material.pbrEnabled && material.reflectionEnabled &&
            material.reflectionIntensity > 0.0f && !baseFixedCubemap;
        const bool glassNeedsRealtime =
            material.glassEnabled && material.glassReflectionEnabled &&
            material.glassReflectionIntensity > 0.0f && !glassFixedCubemap;
        if (baseNeedsRealtime || glassNeedsRealtime) {
            needsRealtime = true;
            break;
        }
    }
    m_environment.SetRealtimeEnabled(needsRealtime);
    if (needsRealtime) {
        Log::Info("realtime reflection capture enabled (a reflection-enabled base or glass "
                  "surface has no fixed cubemap)");
    } else {
        Log::Info("realtime reflection capture not needed: all reflection-enabled surfaces use "
                  "fixed cubemap.png/glasscubemap.png or reflection is disabled");
    }
}

bool Plugin::BuildCamera(CameraFrame& out) const {
    RwCamera* camera = Scene.m_pCamera;
    if (!camera) {
        return false;
    }
    RwFrame* frame = RwCameraGetFrame(camera);
    const RwMatrix* matrix = frame ? RwFrameGetLTM(frame) : nullptr;
    const RwV2d* viewWindow = RwCameraGetViewWindow(camera);
    IDirect3DDevice9* device = D3DContext::Instance().Device();
    if (!matrix || !viewWindow || !device || viewWindow->x <= 0.0f || viewWindow->y <= 0.0f) {
        return false;
    }

    out.position = ToVec3(matrix->pos);
    out.right = Normalize(ToVec3(matrix->right));
    out.up = Normalize(ToVec3(matrix->up));
    out.forward = Normalize(ToVec3(matrix->at));
    // RenderWare's view window is already the tangent of the half-FOV.
    out.tanHalfFovX = viewWindow->x;
    out.tanHalfFovY = viewWindow->y;

    D3DVIEWPORT9 viewport{};
    if (FAILED(device->GetViewport(&viewport))) {
        return false;
    }
    out.viewportWidth = static_cast<int>(viewport.Width);
    out.viewportHeight = static_cast<int>(viewport.Height);
    return out.viewportWidth > 0 && out.viewportHeight > 0;
}

void Plugin::CollectLights(const CameraFrame& camera, bool logDetails,
                           const CPointLight* pointLights, unsigned int pointLightCount) {
    LightingConfig effective = m_config.lighting;
    m_lightCollector.Collect(camera, m_config.virtualSurface.distance, effective, m_lights,
                             &m_lightStats, logDetails, pointLights, pointLightCount);
}

void Plugin::ApplyLightCompatibilityFallback() {
    if (!m_preRenderLightsValid) {
        return;
    }
    const int preCount = m_preRenderLights.pointCount + m_preRenderLights.spotCount;
    const int postCount = m_lights.pointCount + m_lights.spotCount;
    const bool properShaders = IsProperShadersLoaded();
    // Proper Shaders' deferred-light pipeline can clear or replace the visible
    // CPointLights list during its render pass. The 1.0 build collected after
    // gameProcessEvent and remained compatible; retain that snapshot whenever
    // the post-render result is not richer.
    const bool usePreRender =
        (properShaders && preCount >= postCount) || (postCount < preCount);
    if (!usePreRender) {
        return;
    }
    m_lights = m_preRenderLights;
    m_lightStats = m_preRenderLightStats;
    static bool logged = false;
    if (!logged) {
        logged = true;
        Log::Info("UI lighting compatibility: using pre-render light snapshot "
                  "(properShaders=%d preLights=%d postLights=%d)",
                  properShaders ? 1 : 0, preCount, postCount);
    }
}

void Plugin::OnGameProcess() {
    if (!m_initialized || !m_gameReady) {
        m_preRenderLightsValid = false;
        return;
    }

    CameraFrame camera;
    if (BuildCamera(camera)) {
        m_camera = camera;
        m_cameraValid = true;
    }
    if (!m_cameraValid) {
        m_preRenderLightsValid = false;
        return;
    }

    const bool loading = CLoadingScreen::m_bActive || CGenericGameStorage::ms_bLoading ||
                         CStreaming::m_bLoadingScene || !FindPlayerPed();
    if (loading) {
        m_stableGameplayFrames = 0;
    } else if (m_stableGameplayFrames < 1000000u) {
        ++m_stableGameplayFrames;
    }

    if (loading || FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause ||
        CTimer::m_CodePause) {
        g_shadowLightCount = 0;
        m_preRenderLightsValid = false;
        return;
    }

    // Compatibility snapshot for mods (notably Proper Shaders) whose deferred
    // render path changes or clears CPointLights after RenderScene. This uses
    // the existing collector unchanged, just at the 1.0-compatible timing.
    {
        const bool useShadowLights =
            m_addLightHookInstalled && g_shadowLightCount > CPointLights::NumLights;
        CollectLights(m_camera, false,
                      useShadowLights ? g_shadowLights.data() : nullptr,
                      useShadowLights ? g_shadowLightCount : 0u);
        m_preRenderLights = m_lights;
        m_preRenderLightStats = m_lightStats;
        m_preRenderLightsValid = true;
    }

    // skygfx Env vehicle pipeline renders its reflection map before the main
    // scene update. The capture swaps the game camera's raster to the square
    // reflection target, renders the world once, then restores everything.
    if (m_frameCounter >= 30 && m_stableGameplayFrames >= 120) {
        IDirect3DDevice9* device = D3DContext::Instance().Device();
        if (device) {
            m_environment.Update(device, m_camera, m_config.cubemap, m_frameCounter);
        }
    }
}

void Plugin::LogLightDebug() {
    const RwV3d& dirToSun = CTimeCycle::m_vecDirnLightToSun;
    const CColourSet& colours = CTimeCycle::m_CurrentColours;
    Log::Debug("lightDebug clock=%02u:%02u registered=%u raw(point=%u spot=%u dark=%u "
               "vehicle=%u) kinds(point=%u head=%u tail=%u sunDir=%u search=%u sun=%u) "
               "candidates=%u selected(point=%d vehicle=%d search=%d sunDir=%d) "
               "dropped(disabled=%u dark=%u zeroColor=%u invalid=%u range=%u budget=%u)",
               static_cast<unsigned int>(CClock::ms_nGameClockHours),
               static_cast<unsigned int>(CClock::ms_nGameClockMinutes),
               m_lightStats.registered, m_lightStats.rawPoint, m_lightStats.rawSpot,
               m_lightStats.rawDark, m_lightStats.rawVehicle, m_lightStats.identifiedPoint,
               m_lightStats.identifiedVehicleHeadlight,
               m_lightStats.identifiedVehicleTaillight,
               m_lightStats.identifiedSunDirectional, m_lightStats.identifiedSearchlight,
               m_lightStats.identifiedSun, m_lightStats.candidates, m_lights.pointCount,
               m_lights.vehicleCount, m_lights.searchlightCount,
               m_lights.sunDirectionalCount, m_lightStats.droppedDisabled,
               m_lightStats.droppedDark,
               m_lightStats.droppedZeroColor, m_lightStats.droppedInvalid,
               m_lightStats.droppedOutOfRange, m_lightStats.droppedBudget);
    const CVector* storedSun =
        CTimeCycle::m_VectorToSun
            ? &CTimeCycle::m_VectorToSun[CTimeCycle::m_CurrentStoredValue & 0xF]
            : nullptr;
    Log::Debug("lightRaw clock=%02u:%02u sun=%.3f chosenSunDir=(%.3f,%.3f,%.3f) "
               "gameVecDirToSun=(%.3f,%.3f,%.3f) storedSun[%d]=(%.3f,%.3f,%.3f) "
               "sunCore=(%.3f,%.3f,%.3f) ambient=(%.3f,%.3f,%.3f) cloud=%.2f rain=%.2f",
               static_cast<unsigned int>(CClock::ms_nGameClockHours),
               static_cast<unsigned int>(CClock::ms_nGameClockMinutes), m_lights.sunIntensity,
               m_lights.sunDirection.x, m_lights.sunDirection.y, m_lights.sunDirection.z,
               dirToSun.x, dirToSun.y, dirToSun.z, CTimeCycle::m_CurrentStoredValue & 0xF,
               storedSun ? storedSun->x : 0.0f, storedSun ? storedSun->y : 0.0f,
               storedSun ? storedSun->z : 0.0f,
               static_cast<float>(colours.m_nSunCoreRed) / 255.0f,
               static_cast<float>(colours.m_nSunCoreGreen) / 255.0f,
               static_cast<float>(colours.m_nSunCoreBlue) / 255.0f,
               colours.m_fAmbientRed, colours.m_fAmbientGreen, colours.m_fAmbientBlue,
               CWeather::CloudCoverage, CWeather::Rain);
}

void Plugin::OnPresent() {
    if (!m_initialized || !m_gameReady) {
        return;
    }
    if (Im2DHook::CaptureActive()) {
        return;
    }
    if (FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause || CTimer::m_CodePause) {
        g_shadowLightCount = 0;
        return;
    }
    if (m_frameCounter < 30 || m_stableGameplayFrames < 120) {
        g_shadowLightCount = 0;
        return;
    }
    if (CLoadingScreen::m_bActive || CGenericGameStorage::ms_bLoading ||
        CStreaming::m_bLoadingScene || !FindPlayerPed()) {
        m_stableGameplayFrames = 0;
        g_shadowLightCount = 0;
        return;
    }

    IDirect3DDevice9* device = D3DContext::Instance().Device();
    if (!device || !D3DContext::Instance().Ready()) {
        return;
    }

    CameraFrame camera;
    if (BuildCamera(camera)) {
        m_camera = camera;
        m_cameraValid = true;
    }
    if (!m_cameraValid) {
        return;
    }

    // CPointLights is cleared at the start of the next game frame. Collect it
    // here, after GTA's render pass, so lights registered during rendering
    // (vehicle lights and streetlights) are present. The UI uses this snapshot
    // on the following frame (one-frame latency, which is imperceptible).
    const bool detailed = m_config.general.debugMode && (m_frameCounter % 60u) == 0u;
    // CPointLights is normally complete at Present. Use the larger of the live
    // array and the AddLight snapshot; this also covers a path that clears or
    // partially repopulates NumLights before Present.
    const bool useShadowLights =
        m_addLightHookInstalled && g_shadowLightCount > CPointLights::NumLights;
    CollectLights(m_camera, detailed,
                  useShadowLights ? g_shadowLights.data() : nullptr,
                  useShadowLights ? g_shadowLightCount : 0u);
    ApplyLightCompatibilityFallback();
    const unsigned int collectedShadowCount = g_shadowLightCount;
    g_shadowLightCount = 0;
    if (detailed) {
        LogLightDebug();
    }

    if (m_config.general.debugMode && (m_frameCounter % 60u) == 0u) {
        Log::Debug("presentLights frame=%llu sceneCam=%p currentCam=%p shadowLights=%u",
                   static_cast<unsigned long long>(m_frameCounter),
                   static_cast<void*>(Scene.m_pCamera),
                   static_cast<void*>(RwCameraGetCurrentCamera()), collectedShadowCount);
    }
}

void Plugin::OnRenderScene() {
    if (!m_initialized || !m_gameReady || !m_cameraValid) {
        return;
    }
    if (FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause || CTimer::m_CodePause ||
        CLoadingScreen::m_bActive || CGenericGameStorage::ms_bLoading ||
        CStreaming::m_bLoadingScene || !FindPlayerPed()) {
        g_shadowLightCount = 0;
        m_preRenderLightsValid = false;
        m_renderer.SetSceneColorTexture(nullptr, 0, 0, false);
        return;
    }

    // CPointLights is populated during the game's render pass. Reading it here,
    // after RenderScene but before HUD drawing, avoids both the Present hook and
    // the AddLight hook while still seeing street, vehicle and script lights.
    const bool detailed = m_config.general.debugMode && (m_frameCounter % 60u) == 0u;
    const bool useShadowLights =
        m_addLightHookInstalled && g_shadowLightCount > CPointLights::NumLights;
    CollectLights(m_camera, detailed,
                  useShadowLights ? g_shadowLights.data() : nullptr,
                  useShadowLights ? g_shadowLightCount : 0u);
    ApplyLightCompatibilityFallback();
    g_shadowLightCount = 0;
    if (detailed) {
        LogLightDebug();
    }

    // Capture the world render before any UI is drawn. Refraction samples this
    // immutable snapshot, never the backbuffer it is currently rendering into.
    D3DContext& context = D3DContext::Instance();
    if (context.CaptureWorldBackbuffer()) {
        m_renderer.SetSceneColorTexture(context.SceneColorTexture(),
                                        context.SceneColorWidth(),
                                        context.SceneColorHeight(), true);
        m_renderer.SetWorldColorTexture(context.WorldColorTexture(),
                                        context.WorldColorValid());
    } else {
        m_renderer.SetSceneColorTexture(nullptr, 0, 0, false);
        m_renderer.SetWorldColorTexture(nullptr, false);
    }
}

void Plugin::OnDrawing() {
    if (!m_initialized || !m_gameReady) {
        return;
    }
    if (FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause || CTimer::m_CodePause) {
        g_shadowLightCount = 0;
    }
    ++m_frameCounter;

    CameraFrame camera;
    if (BuildCamera(camera)) {
        m_camera = camera;
        m_cameraValid = true;
    }
    if (!m_cameraValid) {
        return;
    }

    // drawingEvent.before is the Render2dStuff start: world rendering and post
    // processing are complete, but HUD/UI sprites have not been drawn yet.
    // Refresh the world-only snapshot here so it matches the final current
    // world pixels; this keeps the UI difference mask from treating ordinary
    // world pixels as UI because an earlier RenderScene snapshot was stale.
    D3DContext& context = D3DContext::Instance();
    if (context.CaptureWorldBackbuffer()) {
        m_renderer.SetSceneColorTexture(context.SceneColorTexture(),
                                        context.SceneColorWidth(),
                                        context.SceneColorHeight(), true);
        m_renderer.SetWorldColorTexture(context.WorldColorTexture(),
                                        context.WorldColorValid());
    } else {
        m_renderer.SetSceneColorTexture(nullptr, 0, 0, false);
        m_renderer.SetWorldColorTexture(nullptr, false);
    }

    if (m_config.general.debugMode && (m_frameCounter % 300u) == 0u) {
        const auto& stats = m_renderer.GetStats();
        const auto& hookStats = m_hook ? m_hook->GetStats() : Im2DHook::Stats{};
        const auto& uiStats = UiDetection::Instance().Stats();
        Log::Debug("uiDraws=%llu confirmed=%llu probable=%llu unknown=%llu nonUi=%llu "
                   "im2d=%llu matched=%llu directApplied=%llu unsupportedDirect=%llu",
                   static_cast<unsigned long long>(uiStats.draws),
                   static_cast<unsigned long long>(uiStats.confirmed),
                   static_cast<unsigned long long>(uiStats.probable),
                   static_cast<unsigned long long>(uiStats.unknown),
                   static_cast<unsigned long long>(uiStats.nonUi),
                   static_cast<unsigned long long>(uiStats.im2dConfirmed),
                   static_cast<unsigned long long>(uiStats.materialMatched),
                   static_cast<unsigned long long>(uiStats.directApplied),
                   static_cast<unsigned long long>(uiStats.unsupportedDirectUi));
        Log::Debug("frame=%llu pbrDraws=%llu fallback=%llu pbrHook=%llu fallbackNoMat=%llu "
                   "env=%d source=%s capture=%u/%u view=%s lights=%d/%d sun=%.3f "
                   "rawLights=%u candidates=%u kinds(P/H/T/SunDir/Search/Sun)=%u/%u/%u/%u/%u/%u",
                   static_cast<unsigned long long>(m_frameCounter),
                   static_cast<unsigned long long>(stats.pbrDraws),
                   static_cast<unsigned long long>(stats.fallbackDraws),
                   static_cast<unsigned long long>(hookStats.pbr),
                   static_cast<unsigned long long>(hookStats.noMaterial),
                   m_environment.HasValidEnvironment() ? 1 : 0,
                   ToString(m_environment.GetInput().source),
                   m_environment.SuccessfulUpdates(), m_environment.FailedUpdates(),
                   ToString(m_renderer.DebugView()), m_lights.pointCount, m_lights.spotCount,
                   m_lights.sunIntensity, m_lightStats.registered, m_lightStats.candidates,
                   m_lightStats.identifiedPoint, m_lightStats.identifiedVehicleHeadlight,
                   m_lightStats.identifiedVehicleTaillight,
                   m_lightStats.identifiedSunDirectional, m_lightStats.identifiedSearchlight,
                   m_lightStats.identifiedSun);
    }
}

void Plugin::OnDeviceLost() {
    if (!m_initialized) {
        return;
    }
    Log::Warning("D3D9 device lost; releasing device resources");
    if (g_presentHook) {
        g_presentHook.reset();
    }
    m_presentHookInstalled = false;
    if (m_hook) {
        m_hook->Uninstall();
    }
    UiDetection::Instance().OnDeviceLost();
    TextureIdentityRegistry::Instance().OnDeviceLost();
    m_environment.OnDeviceLost();
    m_renderer.OnDeviceLost();
    D3DContext::Instance().OnDeviceLost();
    m_cameraValid = false;
}

void Plugin::OnDeviceReset() {
    if (!m_initialized) {
        return;
    }
    Log::Info("D3D9 device reset; recreating resources");
    if (!D3DContext::Instance().OnDeviceReset()) {
        return;
    }
    IDirect3DDevice9* device = D3DContext::Instance().Device();
    if (!m_renderer.OnDeviceReset(device)) {
        return;
    }
    m_renderer.SetDebugViewMode(m_config.general.debugViewMode);
    m_environment.OnDeviceReset(device, m_config.cubemap);
    TextureIdentityRegistry::Instance().Configure(m_config.ui);
    if (m_config.ui.textureIdentity) {
        TextureIdentityRegistry::Instance().InstallD3DXHooks();
    }
    if (!UiDetection::Instance().Initialize(device, m_config.ui, &m_materials) &&
        m_config.ui.monitorD3D9) {
        Log::Warning("D3D9 UI monitor reinitialization failed");
    }
    UpdateRealtimeReflectionEnabled();
    if (m_hook) {
        m_hook->Install();
        m_hook->SetDependencies(&m_renderer, &m_materials, &m_lights, &m_environment.GetInput(),
                                &m_config.lighting, &m_config.virtualSurface);
        m_hook->SetUseDefaultMaterial(m_config.ui.useDefaultMaterialIm2D);
    }
}

void Plugin::Shutdown() {
    if (g_presentHook) {
        g_presentHook.reset();
    }
    m_presentHookInstalled = false;
    if (g_addLightHook) {
        g_addLightHook.reset();
    }
    m_addLightHookInstalled = false;
    g_shadowLightCount = 0;
    if (m_hook) {
        m_hook->Uninstall();
    }
    UiDetection::Instance().Shutdown();
    TextureIdentityRegistry::Instance().UninstallHooks();
    TextureIdentityRegistry::Instance().Clear();
    m_identityHooksInstalled = false;
    m_environment.Shutdown();
    m_renderer.Shutdown();
    D3DContext::Instance().Shutdown();
    TxdRegistry::Instance().UninstallHooks();
    TxdRegistry::Instance().Clear();
    Log::Info("UIShaders shutdown");
    Log::Shutdown();
    m_initialized = false;
    m_gameReady = false;
    m_stableGameplayFrames = 0;
}

} // namespace uipbr
