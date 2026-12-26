#pragma once

#include "config/Config.h"
#include "lighting/LightTypes.h"
#include "render/PbrRenderer.h"
#include "ui/TxdRegistry.h"

#include <RenderWare.h>

#include <cstdint>

namespace uipbr {

class MaterialCatalog;
class PbrRenderer;

// Replaces RenderWare's immediate-mode 2D draw function with a pass-through
// that can render configured materials with the PBR pixel shader. Every input
// is still the exact RwIm2DVertex array produced by the game: positions,
// original UVs, vertex colours and alpha are unchanged. Non-matching textures
// are forwarded to the original function untouched.
class Im2DHook {
public:
    struct Stats {
        std::uint64_t calls = 0;
        std::uint64_t noRaster = 0;
        std::uint64_t noRegistry = 0;
        std::uint64_t noMaterial = 0;
        std::uint64_t pbr = 0;
    };

    static Im2DHook& Instance();

    bool Install();
    void Uninstall();
    void SetDependencies(PbrRenderer* renderer, const MaterialCatalog* materials,
                         const LightFrame* lights, const EnvironmentInput* environment,
                         const LightingConfig* lighting, const VirtualSurfaceConfig* virtualSurface);
    void SetUseDefaultMaterial(bool enabled) { m_useDefaultMaterial = enabled; }

    // Adapter entry for fixed-function D3D9 UI draws that use the exact
    // RwIm2DVertex layout (XYZRHW + diffuse + one texcoord). The caller must
    // have already selected a material by runtime texture identity.
    bool RenderDirect(const TxdRegistry::TextureInfo& texture,
                      const MaterialDefinition& material, RwIm2DVertex* vertices,
                      int numVertices, RwPrimitiveType primitiveType,
                      const unsigned short* indices, int numIndices);

    // Set while the realtime reflection capture renders its scene pass, so no UI draw
    // can be intercepted recursively.
    static void SetCaptureActive(bool active);
    static bool CaptureActive();
    static void SetKnownUiActive(bool active);
    static bool KnownUiActive();

    const Stats& GetStats() const { return m_stats; }
    bool Installed() const { return m_installed; }

private:
    Im2DHook() = default;

    bool TryRender(RwPrimitiveType primitiveType, RwIm2DVertex* vertices, int numVertices);
    bool TryRenderIndexed(RwPrimitiveType primitiveType, RwIm2DVertex* vertices, int numVertices,
                          RwImVertexIndex* indices, int numIndices);
    bool BuildCamera(CameraFrame& out) const;

    static RwBool __cdecl HookPrimitive(RwPrimitiveType primitiveType, RwIm2DVertex* vertices,
                                        RwInt32 numVertices);
    static RwBool __cdecl HookIndexedPrimitive(RwPrimitiveType primitiveType,
                                               RwIm2DVertex* vertices, RwInt32 numVertices,
                                               RwImVertexIndex* indices, RwInt32 numIndices);

    RwIm2DRenderPrimitiveFunction m_originalPrimitive = nullptr;
    RwIm2DRenderIndexedPrimitiveFunction m_originalIndexed = nullptr;
    PbrRenderer* m_renderer = nullptr;
    const MaterialCatalog* m_materials = nullptr;
    const LightFrame* m_lights = nullptr;
    const EnvironmentInput* m_environment = nullptr;
    const LightingConfig* m_lighting = nullptr;
    const VirtualSurfaceConfig* m_virtualSurface = nullptr;
    Stats m_stats{};
    bool m_installed = false;
    bool m_useDefaultMaterial = false;
};

} // namespace uipbr
