#pragma once

#include "config/Config.h"
#include "environment/EnvironmentManager.h"
#include "lighting/GameLightCollector.h"
#include "material/MaterialCatalog.h"
#include "render/PbrRenderer.h"
#include "ui/Im2DHook.h"

#include <cstdint>

namespace uipbr {

class Plugin {
public:
    static Plugin& Instance();

    // Called from DllMain while the ASI is loaded. Installs the CTxdStore hooks
    // early enough to see HUD/font TXDs, then subscribes to game events.
    void EarlyInstall();
    void Shutdown();

    // Called before IDirect3DDevice9::Present. Collects lights and is retained
    // as a controlled path; realtime reflection capture runs in OnGameProcess.
    void OnPresent();

private:
    Plugin() = default;

    void OnInitRw();
    void OnInitGame();
    void OnGameProcess();
    void OnRenderScene();
    void OnDrawing();
    void OnDeviceLost();
    void OnDeviceReset();
    void ScanMaterials();
    void UpdateRealtimeReflectionEnabled();
    void CollectLights(const CameraFrame& camera, bool logDetails = false,
                       const CPointLight* pointLights = nullptr,
                       unsigned int pointLightCount = 0);
    void ApplyLightCompatibilityFallback();
    void LogLightDebug();
    bool BuildCamera(CameraFrame& out) const;
    void InstallPresentHook(IDirect3DDevice9* device);

    AppConfig m_config;
    MaterialCatalog m_materials;
    PbrRenderer m_renderer;
    EnvironmentManager m_environment;
    GameLightCollector m_lightCollector;
    LightFrame m_lights;
    LightDebugStats m_lightStats;
    // Snapshot taken after gameProcessEvent (after AddLight, before RenderScene).
    // Proper Shaders' deferred-light path can clear/replace the post-render
    // CPointLights view; retaining this snapshot restores the 1.0 compatibility
    // timing without changing GameLightCollector.
    LightFrame m_preRenderLights;
    LightDebugStats m_preRenderLightStats;
    bool m_preRenderLightsValid = false;
    CameraFrame m_camera;
    Im2DHook* m_hook = nullptr;

    bool m_earlyInstalled = false;
    bool m_initialized = false;
    bool m_txdHooksInstalled = false;
    bool m_identityHooksInstalled = false;
    bool m_presentHookInstalled = false;
    bool m_addLightHookInstalled = false;
    bool m_gameReady = false;
    std::uint64_t m_frameCounter = 0;
    unsigned int m_stableGameplayFrames = 0;
    bool m_cameraValid = false;
};

} // namespace uipbr
