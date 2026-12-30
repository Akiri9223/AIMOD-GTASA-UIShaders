#include "ui/Im2DHook.h"

#include "common/Log.h"
#include "graphics/D3DContext.h"
#include "material/MaterialCatalog.h"
#include "runtime/TextureIdentity.h"
#include "runtime/UiDetection.h"
#include "ui/TxdRegistry.h"

#include <CMenuManager.h>
#include <CTimer.h>
#include <CScene.h>
#include <RenderWare.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace uipbr {
namespace {

std::atomic<bool> g_captureActive{false};
std::atomic<int> g_knownUiDepth{0};

class KnownUiScope {
public:
    KnownUiScope() { Im2DHook::SetKnownUiActive(true); }
    ~KnownUiScope() { Im2DHook::SetKnownUiActive(false); }
    KnownUiScope(const KnownUiScope&) = delete;
    KnownUiScope& operator=(const KnownUiScope&) = delete;
};

Vec3 ToVec3(const RwV3d& value) {
    return {value.x, value.y, value.z};
}

Vec3 Normalize(const Vec3& value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length < 1e-6f) {
        return {};
    }
    return {value.x / length, value.y / length, value.z / length};
}

} // namespace

Im2DHook& Im2DHook::Instance() {
    static Im2DHook instance;
    return instance;
}

bool Im2DHook::Install() {
    if (m_installed) {
        return true;
    }
    if (!RwEngineInstance) {
        return false;
    }

    RwDevice& device = RWSRCGLOBAL(dOpenDevice);
    if (!device.fpIm2DRenderPrimitive || !device.fpIm2DRenderIndexedPrimitive) {
        return false;
    }

    m_originalPrimitive = device.fpIm2DRenderPrimitive;
    m_originalIndexed = device.fpIm2DRenderIndexedPrimitive;
    device.fpIm2DRenderPrimitive = &Im2DHook::HookPrimitive;
    device.fpIm2DRenderIndexedPrimitive = &Im2DHook::HookIndexedPrimitive;
    m_installed = true;
    Log::Info("RenderWare Im2D hooks installed");
    return true;
}

void Im2DHook::Uninstall() {
    if (!m_installed || !RwEngineInstance) {
        return;
    }
    RwDevice& device = RWSRCGLOBAL(dOpenDevice);
    if (device.fpIm2DRenderPrimitive == &Im2DHook::HookPrimitive) {
        device.fpIm2DRenderPrimitive = m_originalPrimitive;
    }
    if (device.fpIm2DRenderIndexedPrimitive == &Im2DHook::HookIndexedPrimitive) {
        device.fpIm2DRenderIndexedPrimitive = m_originalIndexed;
    }
    m_installed = false;
}

void Im2DHook::SetDependencies(PbrRenderer* renderer, const MaterialCatalog* materials,
                               const LightFrame* lights, const EnvironmentInput* environment,
                               const LightingConfig* lighting,
                               const VirtualSurfaceConfig* virtualSurface) {
    m_renderer = renderer;
    m_materials = materials;
    m_lights = lights;
    m_environment = environment;
    m_lighting = lighting;
    m_virtualSurface = virtualSurface;
}

void Im2DHook::SetCaptureActive(bool active) {
    g_captureActive.store(active, std::memory_order_release);
}

bool Im2DHook::CaptureActive() {
    return g_captureActive.load(std::memory_order_acquire);
}

void Im2DHook::SetKnownUiActive(bool active) {
    if (active) {
        g_knownUiDepth.fetch_add(1, std::memory_order_acq_rel);
    } else {
        g_knownUiDepth.fetch_sub(1, std::memory_order_acq_rel);
    }
}

bool Im2DHook::KnownUiActive() {
    return g_knownUiDepth.load(std::memory_order_acquire) > 0;
}

RwBool __cdecl Im2DHook::HookPrimitive(RwPrimitiveType primitiveType, RwIm2DVertex* vertices,
                                       RwInt32 numVertices) {
    Im2DHook& hook = Instance();
    ++hook.m_stats.calls;
    KnownUiScope knownUi;
    RwBool result = FALSE;
    if (hook.TryRender(primitiveType, vertices, numVertices)) {
        result = TRUE;
    } else if (hook.m_originalPrimitive) {
        result = hook.m_originalPrimitive(primitiveType, vertices, numVertices);
    }
    return result;
}

RwBool __cdecl Im2DHook::HookIndexedPrimitive(RwPrimitiveType primitiveType,
                                              RwIm2DVertex* vertices, RwInt32 numVertices,
                                              RwImVertexIndex* indices, RwInt32 numIndices) {
    Im2DHook& hook = Instance();
    ++hook.m_stats.calls;
    KnownUiScope knownUi;
    RwBool result = FALSE;
    if (hook.TryRenderIndexed(primitiveType, vertices, numVertices, indices, numIndices)) {
        result = TRUE;
    } else if (hook.m_originalIndexed) {
        result = hook.m_originalIndexed(primitiveType, vertices, numVertices, indices, numIndices);
    }
    return result;
}

bool Im2DHook::TryRender(RwPrimitiveType primitiveType, RwIm2DVertex* vertices,
                         int numVertices) {
    if (CaptureActive() || FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause ||
        CTimer::m_CodePause || !m_renderer || !m_materials || !m_lights || !m_environment ||
        !m_lighting || !m_virtualSurface) {
        return false;
    }

    RwRaster* raster = nullptr;
    if (!RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster) || !raster) {
        ++m_stats.noRaster;
        return false;
    }

    TxdRegistry::TextureInfo texture;
    const bool hasTxd = TxdRegistry::Instance().LookupByRaster(raster, texture);

    TextureIdentity identity;
    if (!TextureIdentityRegistry::Instance().ResolveRaster(raster, identity) ||
        !identity.texture) {
        if (hasTxd && texture.texture) {
            if (!TextureIdentityRegistry::Instance().ResolveTexture(texture.texture, identity)) {
                ++m_stats.noRegistry;
                return false;
            }
        } else {
            ++m_stats.noRegistry;
            return false;
        }
    }
    if (hasTxd && texture.texture) {
        TextureIdentityRegistry::Instance().NoteTxdTexture(
            texture.texture, texture.txdName, texture.textureName);
        identity.txdName = texture.txdName;
        identity.textureName = texture.textureName;
    } else {
        texture.texture = identity.texture;
        texture.txdName = identity.txdName;
        texture.textureName = identity.textureName;
    }
    if (!texture.texture) {
        ++m_stats.noRegistry;
        return false;
    }
    // RenderWare masked textures (fonts font1/font2 and several menu assets)
    // use a second mask raster through texture stages. The PBR shader only has
    // one base sampler, so keep the original draw path rather than breaking the
    // mask/alpha.
    if (texture.texture && texture.texture->mask[0] != '\0') {
        ++m_stats.noMaterial;
        return false;
    }

    MaterialCatalog::IdentityMatch match;
    const MaterialDefinition* material = m_materials->FindByIdentity(identity, &match);
    if (!material && !match.excluded && m_useDefaultMaterial) {
        material = &m_materials->DefaultMaterial();
    }
    if (!material) {
        UiDetection::Instance().LogIm2DDraw(identity, nullptr, static_cast<int>(primitiveType),
                                            numVertices, false);
        ++m_stats.noMaterial;
        return false;
    }

    CameraFrame camera;
    if (!BuildCamera(camera)) {
        UiDetection::Instance().LogIm2DDraw(identity, material,
                                            static_cast<int>(primitiveType), numVertices, false);
        return false;
    }

    if (material->refractionEnabled) {
        D3DContext& context = D3DContext::Instance();
        const bool sceneValid = context.CaptureBackbuffer();
        m_renderer->SetSceneColorTexture(context.SceneColorTexture(), context.SceneColorWidth(),
                                         context.SceneColorHeight(), sceneValid);
        m_renderer->SetWorldColorTexture(context.WorldColorTexture(), context.WorldColorValid());
    }

    const bool rendered = m_renderer->RenderPrimitive(
        texture, *material, vertices, numVertices, static_cast<int>(primitiveType), camera,
        *m_lights, *m_environment, *m_lighting, *m_virtualSurface);
    UiDetection::Instance().LogIm2DDraw(identity, material, static_cast<int>(primitiveType),
                                        numVertices, rendered);
    if (rendered) {
        ++m_stats.pbr;
        return true;
    }
    return false;
}

bool Im2DHook::TryRenderIndexed(RwPrimitiveType primitiveType, RwIm2DVertex* vertices,
                                int numVertices, RwImVertexIndex* indices, int numIndices) {
    if (CaptureActive() || FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause ||
        CTimer::m_CodePause || !m_renderer || !m_materials || !m_lights || !m_environment ||
        !m_lighting || !m_virtualSurface) {
        return false;
    }

    RwRaster* raster = nullptr;
    if (!RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster) || !raster) {
        ++m_stats.noRaster;
        return false;
    }

    TxdRegistry::TextureInfo texture;
    const bool hasTxd = TxdRegistry::Instance().LookupByRaster(raster, texture);

    TextureIdentity identity;
    if (!TextureIdentityRegistry::Instance().ResolveRaster(raster, identity) ||
        !identity.texture) {
        if (hasTxd && texture.texture) {
            if (!TextureIdentityRegistry::Instance().ResolveTexture(texture.texture, identity)) {
                ++m_stats.noRegistry;
                return false;
            }
        } else {
            ++m_stats.noRegistry;
            return false;
        }
    }
    if (hasTxd && texture.texture) {
        TextureIdentityRegistry::Instance().NoteTxdTexture(
            texture.texture, texture.txdName, texture.textureName);
        identity.txdName = texture.txdName;
        identity.textureName = texture.textureName;
    } else {
        texture.texture = identity.texture;
        texture.txdName = identity.txdName;
        texture.textureName = identity.textureName;
    }
    if (!texture.texture) {
        ++m_stats.noRegistry;
        return false;
    }
    if (texture.texture && texture.texture->mask[0] != '\0') {
        ++m_stats.noMaterial;
        return false;
    }

    MaterialCatalog::IdentityMatch match;
    const MaterialDefinition* material = m_materials->FindByIdentity(identity, &match);
    if (!material && !match.excluded && m_useDefaultMaterial) {
        material = &m_materials->DefaultMaterial();
    }
    if (!material) {
        UiDetection::Instance().LogIm2DDraw(identity, nullptr, static_cast<int>(primitiveType),
                                            numVertices, false);
        ++m_stats.noMaterial;
        return false;
    }

    CameraFrame camera;
    if (!BuildCamera(camera)) {
        UiDetection::Instance().LogIm2DDraw(identity, material,
                                            static_cast<int>(primitiveType), numVertices, false);
        return false;
    }

    if (material->refractionEnabled) {
        D3DContext& context = D3DContext::Instance();
        const bool sceneValid = context.CaptureBackbuffer();
        m_renderer->SetSceneColorTexture(context.SceneColorTexture(), context.SceneColorWidth(),
                                         context.SceneColorHeight(), sceneValid);
        m_renderer->SetWorldColorTexture(context.WorldColorTexture(), context.WorldColorValid());
    }

    const bool rendered = m_renderer->RenderIndexed(
        texture, *material, vertices, numVertices, indices, numIndices, camera, *m_lights,
        *m_environment, *m_lighting, *m_virtualSurface);
    UiDetection::Instance().LogIm2DDraw(identity, material, static_cast<int>(primitiveType),
                                        numVertices, rendered);
    if (rendered) {
        ++m_stats.pbr;
        return true;
    }
    return false;
}

bool Im2DHook::RenderDirect(const TxdRegistry::TextureInfo& texture,
                            const MaterialDefinition& material, RwIm2DVertex* vertices,
                            int numVertices, RwPrimitiveType primitiveType,
                            const unsigned short* indices, int numIndices) {
    if (CaptureActive() || !m_renderer || !m_lights || !m_environment || !m_lighting ||
        !m_virtualSurface) {
        return false;
    }
    if (!texture.texture && !texture.d3dTexture) {
        return false;
    }
    CameraFrame camera;
    if (!BuildCamera(camera)) {
        return false;
    }
    if (material.refractionEnabled) {
        D3DContext& context = D3DContext::Instance();
        const bool sceneValid = context.CaptureBackbuffer();
        m_renderer->SetSceneColorTexture(context.SceneColorTexture(), context.SceneColorWidth(),
                                         context.SceneColorHeight(), sceneValid);
        m_renderer->SetWorldColorTexture(context.WorldColorTexture(), context.WorldColorValid());
    }
    if (indices && numIndices > 0) {
        return m_renderer->RenderIndexed(texture, material, vertices, numVertices, indices,
                                         numIndices, camera, *m_lights, *m_environment,
                                         *m_lighting, *m_virtualSurface);
    }
    return m_renderer->RenderPrimitive(texture, material, vertices, numVertices,
                                       static_cast<int>(primitiveType), camera, *m_lights,
                                       *m_environment, *m_lighting, *m_virtualSurface);
}

bool Im2DHook::BuildCamera(CameraFrame& out) const {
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
    // RenderWare's view window is already the tangent of the half-FOV. The
    // near clip plane must not be applied here; dividing by it inflates the
    // reconstructed ray cone and makes reflections sample far-off cube faces.
    out.tanHalfFovX = viewWindow->x;
    out.tanHalfFovY = viewWindow->y;

    D3DVIEWPORT9 viewport{};
    if (FAILED(device->GetViewport(&viewport))) {
        return false;
    }
    out.viewportWidth = static_cast<int>(viewport.Width);
    out.viewportHeight = static_cast<int>(viewport.Height);
    static bool loggedCamera = false;
    if (!loggedCamera) {
        loggedCamera = true;
        Log::Info("UI camera: viewWindow=(%.4f,%.4f) near=%.3f tanHalfFov=(%.4f,%.4f) "
                  "viewport=%dx%d aspect=%.4f",
                  viewWindow->x, viewWindow->y, RwCameraGetNearClipPlane(camera), out.tanHalfFovX,
                  out.tanHalfFovY,
                  out.viewportWidth, out.viewportHeight,
                  static_cast<float>(out.viewportWidth) /
                      static_cast<float>(std::max(out.viewportHeight, 1)));
    }
    return out.viewportWidth > 0 && out.viewportHeight > 0;
}

} // namespace uipbr
