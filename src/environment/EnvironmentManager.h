#pragma once

#include "config/Config.h"
#include "render/PbrRenderer.h"

#include <d3d9.h>
#include <windows.h>

#include <cstdint>
#include <string>

struct RwCamera;
struct RwRaster;
struct RwTexture;

namespace uipbr {

// Owns the skygfx Env-style real-time reflection texture: one square 2D
// sphere-map rendered by the game camera. Fixed per-material cubemap.png files
// are loaded by PbrMaterialCache and are not handled here.
class EnvironmentManager {
public:
    bool Initialize(IDirect3DDevice9* device, const CubemapConfig& config);
    void Shutdown();
    void OnDeviceLost();
    bool OnDeviceReset(IDirect3DDevice9* device, const CubemapConfig& config);

    // The capture is only needed when at least one material uses the realtime
    // environment and does not supply a fixed cubemap.
    void SetRealtimeEnabled(bool enabled);

    void Update(IDirect3DDevice9* device, const CameraFrame& camera,
                const CubemapConfig& config, std::uint64_t frameNumber);

    const EnvironmentInput& GetInput() const { return m_input; }
    bool HasValidEnvironment() const { return m_input.valid; }
    unsigned int SuccessfulUpdates() const { return m_successfulUpdates; }
    unsigned int FailedUpdates() const { return m_failedUpdates; }

private:
    bool EnsureTarget(IDirect3DDevice9* device, int size, std::string& error);
    void ReleaseTarget();
    bool Capture(IDirect3DDevice9* device, const CubemapConfig& config, std::string& error);

    IDirect3DDevice9* m_device = nullptr;
    RwRaster* m_colorRaster = nullptr;
    RwRaster* m_depthRaster = nullptr;
    RwTexture* m_reflectionTexture = nullptr;
    int m_size = 0;

    bool m_realtimeEnabled = false;
    bool m_loggedFailure = false;
    unsigned int m_successfulUpdates = 0;
    unsigned int m_failedUpdates = 0;
    EnvironmentInput m_input{};
};

} // namespace uipbr
