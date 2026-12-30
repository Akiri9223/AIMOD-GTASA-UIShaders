#pragma once

#include "config/Config.h"
#include "environment/SphericalHarmonics.h"
#include "lighting/LightTypes.h"
#include "material/MaterialCatalog.h"
#include "render/PbrMaterial.h"
#include "ui/TxdRegistry.h"

#include <RenderWare.h>
#include <d3d9.h>
#include <windows.h>

#include <cstdint>
#include <string>
#include <unordered_set>

namespace uipbr {

struct CameraFrame {
    Vec3 position{};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    float tanHalfFovX = 1.0f;
    float tanHalfFovY = 1.0f;
    int viewportWidth = 0;
    int viewportHeight = 0;
};

enum class EnvironmentSource {
    None,
    Skygfx,
};

struct EnvironmentInput {
    // skygfx Env pipeline result: one 2D sphere-map rendered from the game camera.
    RwTexture* reflectionTexture = nullptr;
    int mipCount = 1;
    bool valid = false;
    bool prefiltered = false;
    EnvironmentSource source = EnvironmentSource::None;
    SH9 sh{};
    float intensity = 1.0f;
};

const char* ToString(EnvironmentSource source);

class PbrRenderer {
public:
    struct Stats {
        std::uint64_t pbrDraws = 0;
        std::uint64_t fallbackDraws = 0;
        std::uint64_t failedDraws = 0;
        std::uint64_t vertices = 0;
    };

    bool Initialize(IDirect3DDevice9* device, int maxTextures);
    void Shutdown();
    void OnDeviceLost();
    bool OnDeviceReset(IDirect3DDevice9* device);

    bool RenderPrimitive(const TxdRegistry::TextureInfo& texture,
                         const MaterialDefinition& material, RwIm2DVertex* vertices,
                         int numVertices, int primitiveType, const CameraFrame& camera,
                         const LightFrame& lights, const EnvironmentInput& environment,
                         const LightingConfig& lightingConfig, const VirtualSurfaceConfig& virtualConfig);

    bool RenderIndexed(const TxdRegistry::TextureInfo& texture,
                       const MaterialDefinition& material, RwIm2DVertex* vertices,
                       int numVertices, const unsigned short* indices, int numIndices,
                       const CameraFrame& camera, const LightFrame& lights,
                       const EnvironmentInput& environment, const LightingConfig& lightingConfig,
                       const VirtualSurfaceConfig& virtualConfig);

    const Stats& GetStats() const { return m_stats; }
    PbrMaterialCache& MaterialCache() { return m_materialCache; }
    void SetSceneColorTexture(IDirect3DTexture9* texture, int width, int height, bool valid) {
        m_sceneColor = texture;
        m_sceneColorWidth = width;
        m_sceneColorHeight = height;
        m_sceneColorValid = valid;
    }
    void SetWorldColorTexture(IDirect3DTexture9* texture, bool valid) {
        m_worldColor = texture;
        m_worldColorValid = valid;
    }
    void SetDebugViewMode(DebugViewMode mode) { m_debugViewMode = mode; }
    DebugViewMode DebugView() const { return m_debugViewMode; }

private:
    bool RenderInternal(const TxdRegistry::TextureInfo& texture,
                        const MaterialDefinition& material, RwIm2DVertex* vertices,
                        int numVertices, const unsigned short* indices, int numIndices,
                        int primitiveType, const CameraFrame& camera, const LightFrame& lights,
                        const EnvironmentInput& environment, const LightingConfig& lightingConfig,
                        const VirtualSurfaceConfig& virtualConfig, int viewModeOverride = -1,
                        bool allowBloom = true, bool skipStateGuard = false,
                        bool disableRefraction = false);

    bool IsGlassDebugMode(DebugViewMode mode) const;
    bool RenderGlassPass(const TxdRegistry::TextureInfo& texture,
                         const MaterialDefinition& material, RwIm2DVertex* vertices,
                         int numVertices, const unsigned short* indices, int numIndices,
                         int primitiveType, const CameraFrame& camera, const LightFrame& lights,
                         const EnvironmentInput& environment,
                         const LightingConfig& lightingConfig,
                         const VirtualSurfaceConfig& virtualConfig,
                         int viewModeOverride = -1, bool premultipliedOverlay = false);

    bool BuildConstants(const MaterialDefinition& material, const PbrMaterialCache::Acquired& maps,
                        const CameraFrame& camera, const LightFrame& lights,
                        const EnvironmentInput& environment, const LightingConfig& lightingConfig,
                        const VirtualSurfaceConfig& virtualConfig, void* outConstants,
                        int viewModeOverride = -1, bool disableRefraction = false,
                        bool glassPass = false) const;

    bool EnsureBloomTargets();
    void ReleaseBloomTargets();
    bool RenderBloom(const MaterialDefinition& material, const TxdRegistry::TextureInfo& texture,
                     RwIm2DVertex* vertices, int numVertices, const unsigned short* indices,
                     int numIndices, int primitiveType, const CameraFrame& camera,
                     const LightFrame& lights, const EnvironmentInput& environment,
                     const LightingConfig& lightingConfig,
                     const VirtualSurfaceConfig& virtualConfig);
    bool DrawBloomFullscreen(IDirect3DPixelShader9* shader, IDirect3DTexture9* source,
                             float dirX, float dirY, float radius, bool additive);

    IDirect3DDevice9* m_device = nullptr;
    IDirect3DPixelShader9* m_pixelShader = nullptr;
    IDirect3DPixelShader9* m_glassPixelShader = nullptr;
    IDirect3DPixelShader9* m_pixelShaderDebug = nullptr;
    IDirect3DPixelShader9* m_glassDebugShader = nullptr;
    IDirect3DPixelShader9* m_bloomBlurShader = nullptr;
    IDirect3DPixelShader9* m_bloomCompositeShader = nullptr;
    IDirect3DTexture9* m_bloomSource = nullptr;
    IDirect3DTexture9* m_bloomScratch = nullptr;
    IDirect3DSurface9* m_bloomSourceSurface = nullptr;
    IDirect3DSurface9* m_bloomScratchSurface = nullptr;
    int m_bloomWidth = 0;
    int m_bloomHeight = 0;
    PbrMaterialCache m_materialCache;
    Stats m_stats{};
    int m_maxTextures = 256;
    bool m_disabled = false;
    bool m_loggedFirstDraw = false;
    IDirect3DTexture9* m_sceneColor = nullptr;
    int m_sceneColorWidth = 0;
    int m_sceneColorHeight = 0;
    bool m_sceneColorValid = false;
    IDirect3DTexture9* m_worldColor = nullptr;
    bool m_worldColorValid = false;
    DebugViewMode m_debugViewMode = DebugViewMode::Full;
    std::unordered_set<std::string> m_loggedTextureKeys;
};

} // namespace uipbr
