#include "runtime/UiDetection.h"

#include "common/Log.h"
#include "common/StringUtil.h"
#include "material/MaterialCatalog.h"
#include "runtime/TextureIdentity.h"
#include "runtime/UiIndex.h"
#include "ui/Im2DHook.h"

#include <CMenuManager.h>
#include <CTimer.h>
#include <safetyhook.hpp>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <type_traits>
#include <vector>

namespace uipbr {
namespace {

constexpr int kVtableCreateTexture = 23;
constexpr int kVtableSetRenderTarget = 37;
constexpr int kVtableSetDepthStencilSurface = 39;
constexpr int kVtableSetTransform = 44;
constexpr int kVtableSetViewport = 47;
constexpr int kVtableSetRenderState = 57;
constexpr int kVtableSetTexture = 65;
constexpr int kVtableSetTextureStageState = 67;
constexpr int kVtableSetSamplerState = 69;
constexpr int kVtableSetScissorRect = 75;
constexpr int kVtableDrawPrimitive = 81;
constexpr int kVtableDrawIndexedPrimitive = 82;
constexpr int kVtableDrawPrimitiveUP = 83;
constexpr int kVtableDrawIndexedPrimitiveUP = 84;
constexpr int kVtableSetVertexDeclaration = 87;
constexpr int kVtableSetFVF = 89;
constexpr int kVtableSetVertexShader = 92;
constexpr int kVtableSetStreamSource = 100;
constexpr int kVtableSetIndices = 104;
constexpr int kVtableSetPixelShader = 107;

UiDetection* g_ui = nullptr;



using CreateTextureFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
using SetRenderTargetFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
using SetDepthStencilSurfaceFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, IDirect3DSurface9*);
using SetTransformFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DTRANSFORMSTATETYPE, const D3DMATRIX*);
using SetViewportFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, const D3DVIEWPORT9*);
using SetRenderStateFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DRENDERSTATETYPE, DWORD);
using SetTextureFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
using SetTextureStageStateFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD);
using SetSamplerStateFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
using SetScissorRectFn = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*);
using DrawPrimitiveFn = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
using DrawIndexedPrimitiveFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
using DrawPrimitiveUPFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
using DrawIndexedPrimitiveUPFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*,
    UINT);
using SetVertexDeclarationFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, IDirect3DVertexDeclaration9*);
using SetFVFFn = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD);
using SetVertexShaderFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, IDirect3DVertexShader9*);
using SetStreamSourceFn = HRESULT (STDMETHODCALLTYPE*)(
    IDirect3DDevice9*, UINT, IDirect3DVertexBuffer9*, UINT, UINT);
using SetIndicesFn = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, IDirect3DIndexBuffer9*);
using SetPixelShaderFn =
    HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, IDirect3DPixelShader9*);
using StateBlockApplyFn = HRESULT (STDMETHODCALLTYPE*)(IDirect3DStateBlock9*);

CreateTextureFn g_originalCreateTexture = nullptr;
SetRenderTargetFn g_originalSetRenderTarget = nullptr;
SetDepthStencilSurfaceFn g_originalSetDepthStencilSurface = nullptr;
SetTransformFn g_originalSetTransform = nullptr;
SetViewportFn g_originalSetViewport = nullptr;
SetRenderStateFn g_originalSetRenderState = nullptr;
SetTextureFn g_originalSetTexture = nullptr;
SetTextureStageStateFn g_originalSetTextureStageState = nullptr;
SetSamplerStateFn g_originalSetSamplerState = nullptr;
SetScissorRectFn g_originalSetScissorRect = nullptr;
DrawPrimitiveFn g_originalDrawPrimitive = nullptr;
DrawIndexedPrimitiveFn g_originalDrawIndexedPrimitive = nullptr;
DrawPrimitiveUPFn g_originalDrawPrimitiveUP = nullptr;
DrawIndexedPrimitiveUPFn g_originalDrawIndexedPrimitiveUP = nullptr;
SetVertexDeclarationFn g_originalSetVertexDeclaration = nullptr;
SetFVFFn g_originalSetFVF = nullptr;
SetVertexShaderFn g_originalSetVertexShader = nullptr;
SetStreamSourceFn g_originalSetStreamSource = nullptr;
SetIndicesFn g_originalSetIndices = nullptr;
SetPixelShaderFn g_originalSetPixelShader = nullptr;
StateBlockApplyFn g_originalStateBlockApply = nullptr;

safetyhook::InlineHook g_hookCreateTexture;
safetyhook::InlineHook g_hookSetRenderTarget;
safetyhook::InlineHook g_hookSetDepthStencilSurface;
safetyhook::InlineHook g_hookSetTransform;
safetyhook::InlineHook g_hookSetViewport;
safetyhook::InlineHook g_hookSetRenderState;
safetyhook::InlineHook g_hookSetTexture;
safetyhook::InlineHook g_hookSetTextureStageState;
safetyhook::InlineHook g_hookSetSamplerState;
safetyhook::InlineHook g_hookSetScissorRect;
safetyhook::InlineHook g_hookDrawPrimitive;
safetyhook::InlineHook g_hookDrawIndexedPrimitive;
safetyhook::InlineHook g_hookDrawPrimitiveUP;
safetyhook::InlineHook g_hookDrawIndexedPrimitiveUP;
safetyhook::InlineHook g_hookSetVertexDeclaration;
safetyhook::InlineHook g_hookSetFVF;
safetyhook::InlineHook g_hookSetVertexShader;
safetyhook::InlineHook g_hookSetStreamSource;
safetyhook::InlineHook g_hookSetIndices;
safetyhook::InlineHook g_hookSetPixelShader;
safetyhook::InlineHook g_hookStateBlockApply;

bool IsInternalDraw() {
    return Im2DHook::KnownUiActive() || Im2DHook::CaptureActive();
}

UiDetection* ForDevice(IDirect3DDevice9* device) {
    return (g_ui && device == g_ui->Device()) ? g_ui : nullptr;
}

bool ToRwPrimitive(D3DPRIMITIVETYPE primitiveType, RwPrimitiveType& out) {
    switch (primitiveType) {
    case D3DPT_TRIANGLELIST:
        out = rwPRIMTYPETRILIST;
        return true;
    case D3DPT_TRIANGLESTRIP:
        out = rwPRIMTYPETRISTRIP;
        return true;
    case D3DPT_TRIANGLEFAN:
        out = rwPRIMTYPETRIFAN;
        return true;
    default:
        return false;
    }
}

int PrimitiveVertexCount(D3DPRIMITIVETYPE primitiveType, UINT primitiveCount) {
    switch (primitiveType) {
    case D3DPT_POINTLIST:
        return static_cast<int>(primitiveCount);
    case D3DPT_LINELIST:
        return static_cast<int>(primitiveCount * 2);
    case D3DPT_LINESTRIP:
        return static_cast<int>(primitiveCount + 1);
    case D3DPT_TRIANGLELIST:
        return static_cast<int>(primitiveCount * 3);
    case D3DPT_TRIANGLESTRIP:
    case D3DPT_TRIANGLEFAN:
        return static_cast<int>(primitiveCount + 2);
    default:
        return static_cast<int>(primitiveCount);
    }
}

std::string HexHash64(std::uint64_t value) {
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%016llX",
                  static_cast<unsigned long long>(value));
    return buffer;
}

std::string DescribeIdentity(const TextureIdentity* identity) {
    if (!identity) {
        return "none";
    }
    std::ostringstream out;
    out << "ptr=" << HexPointer(identity->texture)
        << " d3d=" << HexPointer(identity->d3dTexture)
        << " gen=" << identity->generation
        << " txd=" << (identity->txdName.empty() ? "-" : identity->txdName)
        << " name=" << (identity->textureName.empty() ? "-" : identity->textureName)
        << " path=" << (identity->sourcePath.empty() ? "-" : identity->sourcePath)
        << " size=" << identity->width << "x" << identity->height
        << " fmt=" << static_cast<unsigned int>(identity->format)
        << " rhash=" << (identity->resourceHash ? HexHash64(identity->resourceHash) : "-")
        << " chash=" << (identity->contentHash ? HexHash64(identity->contentHash) : "-")
        << " used=" << identity->usageCount
        << " ui=" << (identity->confirmedUiDraws + identity->probableUiDraws)
        << " nonui=" << identity->nonUiDraws;
    return out.str();
}

HRESULT STDMETHODCALLTYPE HookCreateTexture(IDirect3DDevice9* self, UINT width, UINT height,
                                            UINT levels, DWORD usage, D3DFORMAT format,
                                            D3DPOOL pool, IDirect3DTexture9** texture,
                                            HANDLE* sharedHandle) {
    const HRESULT result = g_originalCreateTexture(
        self, width, height, levels, usage, format, pool, texture, sharedHandle);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && texture && *texture && ui && !IsInternalDraw()) {
        // Do not call GetLevelDesc from the CreateTexture hook. Build the
        // description from the arguments the game already passed.
        D3DSURFACE_DESC desc{};
        desc.Format = format;
        desc.Type = D3DRTYPE_TEXTURE;
        desc.Usage = usage;
        desc.Pool = pool;
        desc.MultiSampleType = D3DMULTISAMPLE_NONE;
        desc.MultiSampleQuality = 0;
        desc.Width = width;
        desc.Height = height;
        ui->OnCreateTexture(*texture, desc);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetRenderTarget(IDirect3DDevice9* self, DWORD index,
                                              IDirect3DSurface9* surface) {
    const HRESULT result = g_originalSetRenderTarget(self, index, surface);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetRenderTarget(index, surface);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetDepthStencilSurface(IDirect3DDevice9* self,
                                                     IDirect3DSurface9* surface) {
    const HRESULT result = g_originalSetDepthStencilSurface(self, surface);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetDepthStencilSurface(surface);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetTransform(IDirect3DDevice9* self, D3DTRANSFORMSTATETYPE state,
                                           const D3DMATRIX* matrix) {
    const HRESULT result = g_originalSetTransform(self, state, matrix);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetTransform(state, matrix);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetViewport(IDirect3DDevice9* self, const D3DVIEWPORT9* viewport) {
    const HRESULT result = g_originalSetViewport(self, viewport);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetViewport(viewport);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetRenderState(IDirect3DDevice9* self, D3DRENDERSTATETYPE state,
                                             DWORD value) {
    const HRESULT result = g_originalSetRenderState(self, state, value);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetRenderState(state, value);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetTexture(IDirect3DDevice9* self, DWORD stage,
                                         IDirect3DBaseTexture9* texture) {
    const HRESULT result = g_originalSetTexture(self, stage, texture);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetTexture(stage, texture);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetTextureStageState(IDirect3DDevice9* self, DWORD stage,
                                                   D3DTEXTURESTAGESTATETYPE state, DWORD value) {
    const HRESULT result = g_originalSetTextureStageState(self, stage, state, value);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnTextureStageState(stage, state, value);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetSamplerState(IDirect3DDevice9* self, DWORD sampler,
                                              D3DSAMPLERSTATETYPE type, DWORD value) {
    const HRESULT result = g_originalSetSamplerState(self, sampler, type, value);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetSamplerState(sampler, type, value);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetScissorRect(IDirect3DDevice9* self, const RECT* rect) {
    const HRESULT result = g_originalSetScissorRect(self, rect);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetScissorRect(rect);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookDrawPrimitive(IDirect3DDevice9* self,
                                            D3DPRIMITIVETYPE primitiveType, UINT startVertex,
                                            UINT primitiveCount) {
    UiDetection* ui = ForDevice(self);
    if (ui && !IsInternalDraw() &&
        ui->TryRenderDirectVertexBuffer(primitiveType, startVertex, primitiveCount)) {
        return S_OK;
    }
    const HRESULT result = g_originalDrawPrimitive(self, primitiveType, startVertex,
                                                              primitiveCount);
    if (ui && !IsInternalDraw()) {
        ui->OnDraw(static_cast<int>(primitiveType),
                   PrimitiveVertexCount(primitiveType, primitiveCount), false, false, 0);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookDrawIndexedPrimitive(IDirect3DDevice9* self,
                                                   D3DPRIMITIVETYPE primitiveType,
                                                   INT baseVertexIndex, UINT minVertexIndex,
                                                   UINT numVertices, UINT startIndex,
                                                   UINT primitiveCount) {
    UiDetection* ui = ForDevice(self);
    if (ui && !IsInternalDraw() &&
        ui->TryRenderDirectIndexedVertexBuffer(primitiveType, baseVertexIndex, minVertexIndex,
                                               numVertices, startIndex, primitiveCount)) {
        return S_OK;
    }
    const HRESULT result = g_originalDrawIndexedPrimitive(
        self, primitiveType, baseVertexIndex, minVertexIndex, numVertices, startIndex,
        primitiveCount);
    if (ui && !IsInternalDraw()) {
        ui->OnDraw(static_cast<int>(primitiveType), static_cast<int>(numVertices), true, false, 0);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookDrawPrimitiveUP(IDirect3DDevice9* self,
                                              D3DPRIMITIVETYPE primitiveType,
                                              UINT primitiveCount, const void* vertexData,
                                              UINT vertexStride) {
    UiDetection* ui = ForDevice(self);
    if (ui && !IsInternalDraw() &&
        ui->TryRenderDirectUp(primitiveType,
                              PrimitiveVertexCount(primitiveType, primitiveCount), vertexData,
                              vertexStride, false, nullptr, D3DFMT_UNKNOWN, 0)) {
        return S_OK;
    }
    const HRESULT result = g_originalDrawPrimitiveUP(
        self, primitiveType, primitiveCount, vertexData, vertexStride);
    if (ui && !IsInternalDraw()) {
        ui->OnDraw(static_cast<int>(primitiveType),
                   PrimitiveVertexCount(primitiveType, primitiveCount), false, true, vertexStride);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookDrawIndexedPrimitiveUP(
    IDirect3DDevice9* self, D3DPRIMITIVETYPE primitiveType, UINT minVertexIndex, UINT numVertices,
    UINT primitiveCount, const void* indexData, D3DFORMAT indexFormat, const void* vertexData,
    UINT vertexStride) {
    UiDetection* ui = ForDevice(self);
    const std::size_t indexCount = UiPrimitiveIndexCount(primitiveType, primitiveCount);
    if (ui && !IsInternalDraw() && indexCount <= INT_MAX &&
        ui->TryRenderDirectUp(primitiveType, static_cast<int>(numVertices), vertexData,
                              vertexStride, true, indexData, indexFormat,
                              static_cast<int>(indexCount), false, false,
                              minVertexIndex)) {
        return S_OK;
    }
    const HRESULT result = g_originalDrawIndexedPrimitiveUP(
        self, primitiveType, minVertexIndex, numVertices, primitiveCount, indexData, indexFormat,
        vertexData, vertexStride);
    if (ui && !IsInternalDraw()) {
        ui->OnDraw(static_cast<int>(primitiveType), static_cast<int>(numVertices), true, true,
                   vertexStride);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetVertexDeclaration(
    IDirect3DDevice9* self, IDirect3DVertexDeclaration9* declaration) {
    const HRESULT result = g_originalSetVertexDeclaration(self, declaration);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetVertexDeclaration(declaration);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetFVF(IDirect3DDevice9* self, DWORD fvf) {
    const HRESULT result = g_originalSetFVF(self, fvf);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetFVF(fvf);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetVertexShader(IDirect3DDevice9* self,
                                              IDirect3DVertexShader9* shader) {
    const HRESULT result = g_originalSetVertexShader(self, shader);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetVertexShader(shader);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetStreamSource(IDirect3DDevice9* self, UINT stream,
                                              IDirect3DVertexBuffer9* data, UINT offset,
                                              UINT stride) {
    const HRESULT result = g_originalSetStreamSource(self, stream, data, offset, stride);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetStreamSource(stream, data, offset, stride);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetIndices(IDirect3DDevice9* self, IDirect3DIndexBuffer9* indices) {
    const HRESULT result = g_originalSetIndices(self, indices);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetIndices(indices);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookSetPixelShader(IDirect3DDevice9* self,
                                             IDirect3DPixelShader9* shader) {
    const HRESULT result = g_originalSetPixelShader(self, shader);
    UiDetection* ui = ForDevice(self);
    if (SUCCEEDED(result) && ui && !IsInternalDraw()) {
        ui->OnSetPixelShader(shader);
    }
    return result;
}

HRESULT STDMETHODCALLTYPE HookStateBlockApply(IDirect3DStateBlock9* self) {
    const HRESULT result = g_originalStateBlockApply(self);
    if (SUCCEEDED(result) && g_ui && !IsInternalDraw()) {
        g_ui->OnStateBlockApplied();
    }
    return result;
}

template <typename T>
bool InstallMethod(void** vtable, int index, T target, safetyhook::InlineHook& hook) {
    if (!vtable || !vtable[index]) {
        return false;
    }
    hook = safetyhook::create_inline(vtable[index], reinterpret_cast<void*>(target));
    return static_cast<bool>(hook);
}

} // namespace

const char* ToString(UiClass value) {
    switch (value) {
    case UiClass::Confirmed:
        return "Confirmed";
    case UiClass::Probable:
        return "Probable";
    case UiClass::Unknown:
        return "Unknown";
    case UiClass::NonUi:
    default:
        return "NonUi";
    }
}

UiDetection& UiDetection::Instance() {
    static UiDetection instance;
    return instance;
}

bool UiDetection::Initialize(IDirect3DDevice9* device, const UiConfig& config,
                             const MaterialCatalog* materials) {
    Shutdown();
    m_config = config;
    m_materials = materials;
    if (!device || !config.monitorD3D9) {
        return false;
    }
    m_device = device;
    g_ui = this;

    void** vtable = *reinterpret_cast<void***>(device);
    if (!vtable) {
        g_ui = nullptr;
        m_device = nullptr;
        return false;
    }

    const unsigned int hookMask = config.monitorHookMask & 0x7FFFFFFFu;
    if (hookMask == 0) {
        m_installed = true;
        Log::Info("D3D9 UI monitor enabled with no hooks (MonitorHookMask=0x0000)");
        return true;
    }

    bool ok = true;
    int installed = 0;
    auto install = [&](int bit, int slot, auto target, auto& original,
                       safetyhook::InlineHook& hook, const char* name) {
        if ((hookMask & (1u << bit)) == 0) {
            return;
        }
        void* address = vtable[slot];
        if (!address) {
            Log::Warning("D3D9 monitor hook %s: vtable slot %d is null", name, slot);
            ok = false;
            return;
        }
        if (!InstallMethod(vtable, slot, target, hook)) {
            Log::Warning("D3D9 monitor hook %s: installation failed (slot=%d target=%p)", name,
                         slot, address);
            ok = false;
            return;
        }
        using Fn = std::remove_reference_t<decltype(original)>;
        original = hook.original<Fn>();
        ++installed;
        Log::Info("D3D9 monitor hook %s installed: slot=%d target=%p", name, slot, address);
    };

    // Bit map is documented in docs/UI_IDENTITY.md. Each hook is installed
    // independently; MonitorHookMask=0 is the safe default.
    install(0, kVtableCreateTexture, &HookCreateTexture, g_originalCreateTexture,
            g_hookCreateTexture, "CreateTexture");
    install(19, kVtableSetRenderTarget, &HookSetRenderTarget, g_originalSetRenderTarget,
            g_hookSetRenderTarget, "SetRenderTarget");
    install(20, kVtableSetDepthStencilSurface, &HookSetDepthStencilSurface,
            g_originalSetDepthStencilSurface, g_hookSetDepthStencilSurface,
            "SetDepthStencilSurface");
    install(1, kVtableSetTransform, &HookSetTransform, g_originalSetTransform, g_hookSetTransform,
            "SetTransform");
    install(2, kVtableSetViewport, &HookSetViewport, g_originalSetViewport, g_hookSetViewport,
            "SetViewport");
    install(3, kVtableSetRenderState, &HookSetRenderState, g_originalSetRenderState,
            g_hookSetRenderState, "SetRenderState");
    install(4, kVtableSetTexture, &HookSetTexture, g_originalSetTexture, g_hookSetTexture,
            "SetTexture");
    install(5, kVtableSetTextureStageState, &HookSetTextureStageState,
            g_originalSetTextureStageState, g_hookSetTextureStageState, "SetTextureStageState");
    install(17, kVtableSetSamplerState, &HookSetSamplerState, g_originalSetSamplerState,
            g_hookSetSamplerState, "SetSamplerState");
    install(6, kVtableSetScissorRect, &HookSetScissorRect, g_originalSetScissorRect,
            g_hookSetScissorRect, "SetScissorRect");
    install(7, kVtableDrawPrimitive, &HookDrawPrimitive, g_originalDrawPrimitive,
            g_hookDrawPrimitive, "DrawPrimitive");
    install(8, kVtableDrawIndexedPrimitive, &HookDrawIndexedPrimitive,
            g_originalDrawIndexedPrimitive, g_hookDrawIndexedPrimitive, "DrawIndexedPrimitive");
    install(9, kVtableDrawPrimitiveUP, &HookDrawPrimitiveUP, g_originalDrawPrimitiveUP,
            g_hookDrawPrimitiveUP, "DrawPrimitiveUP");
    install(10, kVtableDrawIndexedPrimitiveUP, &HookDrawIndexedPrimitiveUP,
            g_originalDrawIndexedPrimitiveUP, g_hookDrawIndexedPrimitiveUP,
            "DrawIndexedPrimitiveUP");
    install(11, kVtableSetFVF, &HookSetFVF, g_originalSetFVF, g_hookSetFVF, "SetFVF");
    install(12, kVtableSetVertexShader, &HookSetVertexShader, g_originalSetVertexShader,
            g_hookSetVertexShader, "SetVertexShader");
    install(13, kVtableSetStreamSource, &HookSetStreamSource, g_originalSetStreamSource,
            g_hookSetStreamSource, "SetStreamSource");
    install(14, kVtableSetIndices, &HookSetIndices, g_originalSetIndices, g_hookSetIndices,
            "SetIndices");
    install(15, kVtableSetPixelShader, &HookSetPixelShader, g_originalSetPixelShader,
            g_hookSetPixelShader, "SetPixelShader");
    install(16, kVtableSetVertexDeclaration, &HookSetVertexDeclaration,
            g_originalSetVertexDeclaration, g_hookSetVertexDeclaration, "SetVertexDeclaration");

    if ((hookMask & (1u << 18)) != 0) {
        IDirect3DStateBlock9* stateBlock = nullptr;
        if (SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL, &stateBlock)) && stateBlock) {
            void** stateBlockVtable = *reinterpret_cast<void***>(stateBlock);
            if (InstallMethod(stateBlockVtable, 5, &HookStateBlockApply,
                              g_hookStateBlockApply)) {
                g_originalStateBlockApply = g_hookStateBlockApply.original<StateBlockApplyFn>();
                ++installed;
                Log::Info("D3D9 monitor hook StateBlock::Apply installed");
            } else {
                Log::Warning("D3D9 monitor hook StateBlock::Apply installation failed");
            }
            stateBlock->Release();
        } else {
            Log::Warning("D3D9 monitor could not create a probe state block for Apply tracking");
        }
    }

    if (!ok) {
        Shutdown();
        Log::Warning("D3D9 UI monitor hook installation failed; all installed hooks rolled back");
        return false;
    }

    // Seed the state cache from the device so the first direct draw has a
    // meaningful classification even before the game sets every state again.
    device->GetRenderState(D3DRS_ZENABLE, &m_renderStates[D3DRS_ZENABLE]);
    device->GetRenderState(D3DRS_ZWRITEENABLE, &m_renderStates[D3DRS_ZWRITEENABLE]);
    device->GetRenderState(D3DRS_ALPHABLENDENABLE, &m_renderStates[D3DRS_ALPHABLENDENABLE]);
    device->GetViewport(&m_viewport);
    device->GetScissorRect(&m_scissor);
    DWORD initialFvf = 0;
    if (SUCCEEDED(device->GetFVF(&initialFvf))) {
        OnSetFVF(initialFvf);
    }
    for (DWORD stage = 0; stage < 8; ++stage) {
        DWORD value = 0;
        if (SUCCEEDED(device->GetTextureStageState(stage, D3DTSS_COLOROP, &value))) {
            m_textureStageColorOp[stage] = value;
        }
        if (SUCCEEDED(device->GetTextureStageState(stage, D3DTSS_ALPHAOP, &value))) {
            m_textureStageAlphaOp[stage] = value;
        }
    }
    for (DWORD sampler = 0; sampler < 16; ++sampler) {
        for (DWORD type = 0; type < 14; ++type) {
            DWORD value = 0;
            if (SUCCEEDED(device->GetSamplerState(
                    sampler, static_cast<D3DSAMPLERSTATETYPE>(type), &value))) {
                m_samplerStates[sampler][type] = value;
            }
        }
    }
    IDirect3DVertexDeclaration9* vertexDeclaration = nullptr;
    if (SUCCEEDED(device->GetVertexDeclaration(&vertexDeclaration))) {
        OnSetVertexDeclaration(vertexDeclaration);
        if (vertexDeclaration) {
            vertexDeclaration->Release();
        }
    }
    IDirect3DVertexShader9* vertexShader = nullptr;
    IDirect3DPixelShader9* pixelShader = nullptr;
    if (SUCCEEDED(device->GetVertexShader(&vertexShader))) {
        m_hasVertexShader = vertexShader != nullptr;
        if (vertexShader) {
            vertexShader->Release();
        }
    }
    if (SUCCEEDED(device->GetPixelShader(&pixelShader))) {
        m_hasPixelShader = pixelShader != nullptr;
        if (pixelShader) {
            pixelShader->Release();
        }
    }
    for (UINT stream = 0; stream < 16; ++stream) {
        IDirect3DVertexBuffer9* vertexBuffer = nullptr;
        UINT offset = 0;
        UINT stride = 0;
        if (SUCCEEDED(device->GetStreamSource(stream, &vertexBuffer, &offset, &stride))) {
            OnSetStreamSource(stream, vertexBuffer, offset, stride);
            if (vertexBuffer) {
                vertexBuffer->Release();
            }
        }
    }
    IDirect3DIndexBuffer9* indexBuffer = nullptr;
    if (SUCCEEDED(device->GetIndices(&indexBuffer))) {
        OnSetIndices(indexBuffer);
        if (indexBuffer) {
            indexBuffer->Release();
        }
    }
    IDirect3DSurface9* backBuffer = nullptr;
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer))) {
        m_backBuffer = backBuffer;
        if (backBuffer) {
            backBuffer->Release();
        }
    }
    for (DWORD index = 0; index < 4; ++index) {
        IDirect3DSurface9* target = nullptr;
        if (SUCCEEDED(device->GetRenderTarget(index, &target))) {
            OnSetRenderTarget(index, target);
            if (target) {
                target->Release();
            }
        }
    }
    IDirect3DSurface9* depthSurface = nullptr;
    if (SUCCEEDED(device->GetDepthStencilSurface(&depthSurface))) {
        OnSetDepthStencilSurface(depthSurface);
        if (depthSurface) {
            depthSurface->Release();
        }
    }
    device->GetTransform(D3DTS_PROJECTION, &m_projection);
    m_hasProjection = true;
    // Texture bindings are read only from the CPU-side SetTexture cache in
    // OnDraw. The cached pointer is a lookup key and is never dereferenced, so
    // a StateBlock side effect can only make identity unavailable, not crash.
    m_installed = true;
    Log::Info("D3D9 UI monitor ready: hooks=%d mask=0x%04X directUP=%d directVB=%d "
              "defaultMaterial=%d",
              installed, hookMask, m_config.applyDirect3D ? 1 : 0,
              m_config.applyDirectVertexBuffer ? 1 : 0, m_config.useDefaultMaterial ? 1 : 0);
    return true;
}

void UiDetection::Shutdown() {
    if (g_hookCreateTexture) g_hookCreateTexture.reset();
    if (g_hookSetRenderTarget) g_hookSetRenderTarget.reset();
    if (g_hookSetDepthStencilSurface) g_hookSetDepthStencilSurface.reset();
    if (g_hookSetTransform) g_hookSetTransform.reset();
    if (g_hookSetViewport) g_hookSetViewport.reset();
    if (g_hookSetRenderState) g_hookSetRenderState.reset();
    if (g_hookSetTexture) g_hookSetTexture.reset();
    if (g_hookSetTextureStageState) g_hookSetTextureStageState.reset();
    if (g_hookSetSamplerState) g_hookSetSamplerState.reset();
    if (g_hookSetScissorRect) g_hookSetScissorRect.reset();
    if (g_hookDrawPrimitive) g_hookDrawPrimitive.reset();
    if (g_hookDrawIndexedPrimitive) g_hookDrawIndexedPrimitive.reset();
    if (g_hookDrawPrimitiveUP) g_hookDrawPrimitiveUP.reset();
    if (g_hookDrawIndexedPrimitiveUP) g_hookDrawIndexedPrimitiveUP.reset();
    if (g_hookSetVertexDeclaration) g_hookSetVertexDeclaration.reset();
    if (g_hookSetFVF) g_hookSetFVF.reset();
    if (g_hookSetVertexShader) g_hookSetVertexShader.reset();
    if (g_hookSetStreamSource) g_hookSetStreamSource.reset();
    if (g_hookSetIndices) g_hookSetIndices.reset();
    if (g_hookSetPixelShader) g_hookSetPixelShader.reset();
    if (g_hookStateBlockApply) g_hookStateBlockApply.reset();
    g_originalCreateTexture = nullptr;
    g_originalSetRenderTarget = nullptr;
    g_originalSetDepthStencilSurface = nullptr;
    g_originalSetTransform = nullptr;
    g_originalSetViewport = nullptr;
    g_originalSetRenderState = nullptr;
    g_originalSetTexture = nullptr;
    g_originalSetTextureStageState = nullptr;
    g_originalSetSamplerState = nullptr;
    g_originalSetScissorRect = nullptr;
    g_originalDrawPrimitive = nullptr;
    g_originalDrawIndexedPrimitive = nullptr;
    g_originalDrawPrimitiveUP = nullptr;
    g_originalDrawIndexedPrimitiveUP = nullptr;
    g_originalSetVertexDeclaration = nullptr;
    g_originalSetFVF = nullptr;
    g_originalSetVertexShader = nullptr;
    g_originalSetStreamSource = nullptr;
    g_originalSetIndices = nullptr;
    g_originalSetPixelShader = nullptr;
    g_originalStateBlockApply = nullptr;
    g_ui = nullptr;
    m_installed = false;
    m_device = nullptr;
    m_materials = nullptr;
    m_hasVertexShader = false;
    m_hasPixelShader = false;
    m_fvf = 0;
    m_fvfLayout = FvfLayout{};
    m_hasVertexDeclaration = false;
    m_vertexLayout = VertexLayout{};
    m_vertexDeclarationDesc.clear();
    for (auto& texture : m_textures) {
        texture = nullptr;
    }
    for (auto& stream : m_streams) {
        stream = StreamState{};
    }
    m_indexBuffer = nullptr;
    m_indexFormat = D3DFMT_UNKNOWN;
    m_indexBufferSize = 0;
    m_hasStream = false;
    m_hasIndices = false;
    for (auto& target : m_renderTargets) {
        target = nullptr;
    }
    m_depthSurface = nullptr;
    m_backBuffer = nullptr;
}

void UiDetection::OnDeviceLost() {
    Shutdown();
}

void UiDetection::OnStateBlockApplied() {
    RefreshStateFromDevice();
}

void UiDetection::RefreshStateFromDevice() {
    if (!m_device) {
        return;
    }
    DWORD value = 0;
    if (SUCCEEDED(m_device->GetRenderState(D3DRS_ZENABLE, &value))) {
        m_renderStates[D3DRS_ZENABLE] = value;
    }
    if (SUCCEEDED(m_device->GetRenderState(D3DRS_ZWRITEENABLE, &value))) {
        m_renderStates[D3DRS_ZWRITEENABLE] = value;
    }
    if (SUCCEEDED(m_device->GetRenderState(D3DRS_ALPHABLENDENABLE, &value))) {
        m_renderStates[D3DRS_ALPHABLENDENABLE] = value;
    }
    D3DVIEWPORT9 viewport{};
    if (SUCCEEDED(m_device->GetViewport(&viewport))) {
        m_viewport = viewport;
    }
    RECT scissor{};
    if (SUCCEEDED(m_device->GetScissorRect(&scissor))) {
        m_scissor = scissor;
    }
    D3DMATRIX projection{};
    if (SUCCEEDED(m_device->GetTransform(D3DTS_PROJECTION, &projection))) {
        m_projection = projection;
        m_hasProjection = true;
    }
    DWORD fvf = 0;
    if (SUCCEEDED(m_device->GetFVF(&fvf))) {
        OnSetFVF(fvf);
    }
    IDirect3DVertexDeclaration9* declaration = nullptr;
    if (SUCCEEDED(m_device->GetVertexDeclaration(&declaration))) {
        OnSetVertexDeclaration(declaration);
        if (declaration) {
            declaration->Release();
        }
    }
    IDirect3DVertexShader9* vertexShader = nullptr;
    if (SUCCEEDED(m_device->GetVertexShader(&vertexShader))) {
        OnSetVertexShader(vertexShader);
        if (vertexShader) {
            vertexShader->Release();
        }
    }
    IDirect3DPixelShader9* pixelShader = nullptr;
    if (SUCCEEDED(m_device->GetPixelShader(&pixelShader))) {
        OnSetPixelShader(pixelShader);
        if (pixelShader) {
            pixelShader->Release();
        }
    }
    for (DWORD stage = 0; stage < 16; ++stage) {
        IDirect3DBaseTexture9* texture = nullptr;
        if (SUCCEEDED(m_device->GetTexture(stage, &texture))) {
            OnSetTexture(stage, texture);
            if (texture) {
                texture->Release();
            }
        }
    }
    for (DWORD stage = 0; stage < 8; ++stage) {
        DWORD colorOp = 0;
        DWORD alphaOp = 0;
        if (SUCCEEDED(m_device->GetTextureStageState(stage, D3DTSS_COLOROP, &colorOp))) {
            OnTextureStageState(stage, D3DTSS_COLOROP, colorOp);
        }
        if (SUCCEEDED(m_device->GetTextureStageState(stage, D3DTSS_ALPHAOP, &alphaOp))) {
            OnTextureStageState(stage, D3DTSS_ALPHAOP, alphaOp);
        }
    }
    for (DWORD sampler = 0; sampler < 16; ++sampler) {
        for (DWORD type = 0; type < 14; ++type) {
            DWORD samplerValue = 0;
            if (SUCCEEDED(m_device->GetSamplerState(
                    sampler, static_cast<D3DSAMPLERSTATETYPE>(type), &samplerValue))) {
                OnSetSamplerState(sampler, static_cast<D3DSAMPLERSTATETYPE>(type), samplerValue);
            }
        }
    }
    for (UINT stream = 0; stream < 16; ++stream) {
        IDirect3DVertexBuffer9* vertexBuffer = nullptr;
        UINT offset = 0;
        UINT stride = 0;
        if (SUCCEEDED(m_device->GetStreamSource(stream, &vertexBuffer, &offset, &stride))) {
            OnSetStreamSource(stream, vertexBuffer, offset, stride);
            if (vertexBuffer) {
                vertexBuffer->Release();
            }
        }
    }
    IDirect3DIndexBuffer9* indexBuffer = nullptr;
    if (SUCCEEDED(m_device->GetIndices(&indexBuffer))) {
        OnSetIndices(indexBuffer);
        if (indexBuffer) {
            indexBuffer->Release();
        }
    }
    for (DWORD index = 0; index < 4; ++index) {
        IDirect3DSurface9* target = nullptr;
        if (SUCCEEDED(m_device->GetRenderTarget(index, &target))) {
            OnSetRenderTarget(index, target);
            if (target) {
                target->Release();
            }
        }
    }
    IDirect3DSurface9* depthSurface = nullptr;
    if (SUCCEEDED(m_device->GetDepthStencilSurface(&depthSurface))) {
        OnSetDepthStencilSurface(depthSurface);
        if (depthSurface) {
            depthSurface->Release();
        }
    }
}

void UiDetection::OnSetTexture(DWORD stage, IDirect3DBaseTexture9* texture) {
    if (stage < 16) {
        m_textures[stage] = texture;
    }
}

void UiDetection::OnSetRenderState(D3DRENDERSTATETYPE state, DWORD value) {
    if (static_cast<unsigned int>(state) < 256) {
        m_renderStates[state] = value;
    }
}

void UiDetection::OnSetViewport(const D3DVIEWPORT9* viewport) {
    if (viewport) {
        m_viewport = *viewport;
    }
}

void UiDetection::OnSetScissorRect(const RECT* rect) {
    if (rect) {
        m_scissor = *rect;
    }
}

void UiDetection::OnSetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) {
    if (state == D3DTS_PROJECTION && matrix) {
        m_projection = *matrix;
        m_hasProjection = true;
    }
}

void UiDetection::OnSetFVF(DWORD fvf) {
    m_fvf = fvf;
    m_fvfLayout = FvfLayout{};
    ParseUiFvf(fvf, &m_fvfLayout);
}

void UiDetection::OnSetVertexDeclaration(IDirect3DVertexDeclaration9* declaration) {
    m_vertexLayout = VertexLayout{};
    m_vertexDeclarationDesc.clear();
    if (!declaration) {
        m_hasVertexDeclaration = false;
        return;
    }
    m_hasVertexDeclaration = true;

    D3DVERTEXELEMENT9 elements[32]{};
    UINT count = 32;
    if (FAILED(declaration->GetDeclaration(elements, &count))) {
        return;
    }
    std::ostringstream desc;
    for (UINT i = 0; i < count && i < 12; ++i) {
        const D3DVERTEXELEMENT9& element = elements[i];
        if (element.Type == D3DDECLTYPE_UNUSED) {
            break;
        }
        if (i != 0) {
            desc << "|";
        }
        desc << static_cast<unsigned int>(element.Stream) << ":"
             << static_cast<unsigned int>(element.Usage) << "/"
             << static_cast<unsigned int>(element.UsageIndex) << "="
             << static_cast<unsigned int>(element.Type) << "@" << element.Offset;
    }
    m_vertexDeclarationDesc = desc.str();

    int positionElements = 0;
    int colorElements = 0;
    int texcoordElements = 0;
    bool sensitiveExtra = false;
    for (UINT i = 0; i < count; ++i) {
        const D3DVERTEXELEMENT9& element = elements[i];
        if (element.Type == D3DDECLTYPE_UNUSED) {
            break;
        }
        if (element.Usage == D3DDECLUSAGE_POSITIONT && element.UsageIndex == 0 &&
            element.Type == D3DDECLTYPE_FLOAT4 && element.Stream == 0 &&
            element.Method == D3DDECLMETHOD_DEFAULT) {
            ++positionElements;
            m_vertexLayout.positionT = true;
            m_vertexLayout.positionOffset = element.Offset;
        } else if (element.Usage == D3DDECLUSAGE_COLOR && element.UsageIndex == 0 &&
                   element.Type == D3DDECLTYPE_D3DCOLOR && element.Stream == 0 &&
                   element.Method == D3DDECLMETHOD_DEFAULT) {
            ++colorElements;
            m_vertexLayout.diffuse = true;
            m_vertexLayout.colorOffset = element.Offset;
        } else if (element.Usage == D3DDECLUSAGE_TEXCOORD && element.UsageIndex == 0 &&
                   element.Type == D3DDECLTYPE_FLOAT2 && element.Stream == 0 &&
                   element.Method == D3DDECLMETHOD_DEFAULT) {
            ++texcoordElements;
            m_vertexLayout.texcoord0 = true;
            m_vertexLayout.texcoordOffset = element.Offset;
        } else if (element.Usage == D3DDECLUSAGE_POSITION ||
                   element.Usage == D3DDECLUSAGE_POSITIONT ||
                   element.Usage == D3DDECLUSAGE_COLOR ||
                   element.Usage == D3DDECLUSAGE_TEXCOORD) {
            // Extra position/color/texcoord semantics can affect fixed-function
            // or vertex-shader input behavior; keep the fallback path.
            sensitiveExtra = true;
        }
    }

    // Extra non-color/non-texcoord elements (for example NORMAL or TANGENT)
    // do not change the required POSITIONT + DIFFUSE + TEXCOORD0 contract.
    m_vertexLayout.convertible =
        !sensitiveExtra && positionElements == 1 && colorElements == 1 &&
        texcoordElements == 1 && m_vertexLayout.positionT && m_vertexLayout.diffuse &&
        m_vertexLayout.texcoord0;
    m_vertexLayout.valid =
        m_vertexLayout.convertible && m_vertexLayout.positionOffset == 0 &&
        m_vertexLayout.colorOffset == 16 && m_vertexLayout.texcoordOffset == 20;
}

bool UiDetection::ParseUiFvf(DWORD fvf, FvfLayout* out) {
    if (!out) {
        return false;
    }
    *out = {};
    const DWORD allowed = D3DFVF_POSITION_MASK | D3DFVF_NORMAL | D3DFVF_PSIZE | D3DFVF_DIFFUSE |
                          D3DFVF_SPECULAR | D3DFVF_TEXCOUNT_MASK;
    if ((fvf & ~allowed) != 0 || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW ||
        (fvf & D3DFVF_DIFFUSE) == 0) {
        return false;
    }
    const UINT texCount =
        (fvf & static_cast<DWORD>(D3DFVF_TEXCOUNT_MASK)) >> D3DFVF_TEXCOUNT_SHIFT;
    if (texCount < 1) {
        return false;
    }
    UINT offset = 16; // XYZRHW, FLOAT4
    if ((fvf & D3DFVF_NORMAL) != 0) {
        offset += 12;
    }
    if ((fvf & D3DFVF_PSIZE) != 0) {
        offset += 4;
    }
    out->colorOffset = offset;
    offset += 4;
    if ((fvf & D3DFVF_SPECULAR) != 0) {
        offset += 4;
    }
    out->texcoordOffset = offset;
    out->requiredStride = offset + texCount * 8u;
    out->valid = true;
    return true;
}

bool UiDetection::LayoutFitsStride(UINT stride) const {
    if (!m_hasVertexDeclaration) {
        return true;
    }
    if (!m_vertexLayout.convertible) {
        return false;
    }
    if (m_vertexLayout.positionOffset > stride ||
        stride - m_vertexLayout.positionOffset < 16 ||
        m_vertexLayout.colorOffset > stride ||
        stride - m_vertexLayout.colorOffset < 4 ||
        m_vertexLayout.texcoordOffset > stride ||
        stride - m_vertexLayout.texcoordOffset < 8) {
        return false;
    }
    const UINT positionBegin = m_vertexLayout.positionOffset;
    const UINT positionEnd = positionBegin + 16;
    const UINT colorBegin = m_vertexLayout.colorOffset;
    const UINT colorEnd = colorBegin + 4;
    const UINT texcoordBegin = m_vertexLayout.texcoordOffset;
    const UINT texcoordEnd = texcoordBegin + 8;
    const bool overlaps = (positionBegin < colorEnd && colorBegin < positionEnd) ||
                          (positionBegin < texcoordEnd && texcoordBegin < positionEnd) ||
                          (colorBegin < texcoordEnd && texcoordBegin < colorEnd);
    return !overlaps;
}

void UiDetection::ReadUiVertex(const void* source, void* out) const {
    auto& vertex = *static_cast<RwIm2DVertex*>(out);
    vertex = {};
    const auto* bytes = static_cast<const std::uint8_t*>(source);
    if (m_hasVertexDeclaration && !m_vertexLayout.valid) {
        std::memcpy(&vertex.x, bytes + m_vertexLayout.positionOffset, 16);
        std::memcpy(&vertex.emissiveColor, bytes + m_vertexLayout.colorOffset, 4);
        std::memcpy(&vertex.u, bytes + m_vertexLayout.texcoordOffset, 8);
    } else if (!m_hasVertexDeclaration && m_fvfLayout.valid) {
        std::memcpy(&vertex.x, bytes, 16);
        std::memcpy(&vertex.emissiveColor, bytes + m_fvfLayout.colorOffset, 4);
        std::memcpy(&vertex.u, bytes + m_fvfLayout.texcoordOffset, 8);
    } else {
        std::memcpy(&vertex, source, sizeof(RwIm2DVertex));
    }
}

void UiDetection::OnSetVertexShader(IDirect3DVertexShader9* shader) {
    m_hasVertexShader = shader != nullptr;
}

void UiDetection::OnSetPixelShader(IDirect3DPixelShader9* shader) {
    m_hasPixelShader = shader != nullptr;
}

void UiDetection::OnSetStreamSource(UINT stream, IDirect3DVertexBuffer9* data, UINT offset,
                                    UINT stride) {
    if (stream >= 16) {
        return;
    }
    StreamState state;
    state.buffer = data;
    state.offset = offset;
    state.stride = stride;
    if (data) {
        D3DVERTEXBUFFER_DESC desc{};
        if (SUCCEEDED(data->GetDesc(&desc))) {
            state.size = desc.Size;
        }
    }
    m_streams[stream] = state;
    m_hasStream = false;
    for (const auto& entry : m_streams) {
        if (entry.buffer) {
            m_hasStream = true;
            break;
        }
    }
}

void UiDetection::OnSetIndices(IDirect3DIndexBuffer9* indices) {
    m_indexBuffer = indices;
    m_indexFormat = D3DFMT_UNKNOWN;
    m_indexBufferSize = 0;
    if (indices) {
        D3DINDEXBUFFER_DESC desc{};
        if (SUCCEEDED(indices->GetDesc(&desc))) {
            m_indexFormat = desc.Format;
            m_indexBufferSize = desc.Size;
        }
    }
    m_hasIndices = indices != nullptr;
}

void UiDetection::OnCreateTexture(IDirect3DTexture9* texture, const D3DSURFACE_DESC& desc) {
    TextureIdentityRegistry::Instance().NoteD3DCreateTexture(texture, desc);
}

void UiDetection::OnTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE state, DWORD value) {
    if (stage >= 8) {
        return;
    }
    if (state == D3DTSS_COLOROP) {
        m_textureStageColorOp[stage] = value;
    } else if (state == D3DTSS_ALPHAOP) {
        m_textureStageAlphaOp[stage] = value;
    }
}

void UiDetection::OnSetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) {
    const DWORD typeIndex = static_cast<DWORD>(type);
    if (sampler < 16 && typeIndex < 14) {
        m_samplerStates[sampler][typeIndex] = value;
    }
}

void UiDetection::OnSetRenderTarget(DWORD index, IDirect3DSurface9* surface) {
    if (index < 4) {
        m_renderTargets[index] = surface;
    }
}

void UiDetection::OnSetDepthStencilSurface(IDirect3DSurface9* surface) {
    m_depthSurface = surface;
}

UiClass UiDetection::ClassifyDirectDraw(int primitiveType, int vertexCount,
                                         const TextureIdentity* identity,
                                         const MaterialDefinition* material,
                                         int* outConfidence) const {
    (void)primitiveType;
    (void)vertexCount;
    const bool zEnable = m_renderStates[D3DRS_ZENABLE] != 0;
    const bool zWrite = m_renderStates[D3DRS_ZWRITEENABLE] != 0;
    const bool alphaBlend = m_renderStates[D3DRS_ALPHABLENDENABLE] != 0;
    const bool ortho = m_hasProjection && std::fabs(m_projection._44 - 1.0f) < 0.05f;
    const bool fvfRhw = m_hasVertexDeclaration
                            ? m_vertexLayout.convertible
                            : ((m_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW);
    const bool menuActive = FrontEndMenuManager.m_bMenuActive;
    const bool customShader = m_hasVertexShader || m_hasPixelShader;

    int score = 0;
    if (!zEnable) score += 20;
    if (!zWrite) score += 15;
    if (alphaBlend) score += 20;
    if (ortho) score += 25;
    if (fvfRhw) score += 20;
    if (menuActive) score += 15;
    if (identity) score += 5;
    if (material) score += 10;
    // Geometry evidence: screen-space UI is usually a tiny triangle quad.
    if (primitiveType == D3DPT_TRIANGLELIST || primitiveType == D3DPT_TRIANGLESTRIP ||
        primitiveType == D3DPT_TRIANGLEFAN) {
        score += 5;
    }
    if (vertexCount > 0 && vertexCount <= 16) {
        score += 5;
    }
    // Usage history is weak evidence only; a single early misclassification
    // must not permanently pin a texture to one class.
    if (identity) {
        const std::uint64_t uiDraws = identity->confirmedUiDraws + identity->probableUiDraws;
        if (uiDraws >= 4 && uiDraws >= identity->nonUiDraws) {
            score += 5;
        } else if (identity->nonUiDraws >= 8 && identity->nonUiDraws > uiDraws) {
            score -= 5;
        }
    }
    if (zEnable && zWrite && !alphaBlend) score -= 70;
    if (customShader) score -= 15;
    score = std::clamp(score, 0, 100);
    if (outConfidence) {
        *outConfidence = score;
    }

    if (score < 12 || (zEnable && zWrite && !alphaBlend && !ortho && !fvfRhw)) {
        return UiClass::NonUi;
    }
    if (score < m_config.minConfidence) {
        return UiClass::Unknown;
    }
    if (score >= 85 && (menuActive || fvfRhw || ortho)) {
        return UiClass::Confirmed;
    }
    return UiClass::Probable;
}

void UiDetection::OnDraw(int primitiveType, int vertexCount, bool indexed, bool up,
                         UINT vertexStride) {
    ++m_drawCounter;
    ++m_stats.draws;
    m_lastStageMask = 0;
    for (DWORD stage = 0; stage < 16; ++stage) {
        if (m_textures[stage]) {
            m_lastStageMask |= (1u << stage);
        }
    }
    // VB and UP hooks both run TryRenderDirect* before the original draw, so a
    // specific reject reason is already available here. Do not overwrite it
    // with a generic "not-up" marker.

    // Draw hooks must not call back into D3D9. Use only the CPU-side SetTexture
    // cache. The cached pointer is used as a lookup key, never dereferenced,
    // because state blocks can change bindings without going through the
    // device SetTexture hook.
    IDirect3DBaseTexture9* base = m_textures[0];
    if (!base) {
        for (DWORD stage = 1; stage < 16; ++stage) {
            if (m_textures[stage]) {
                base = m_textures[stage];
                break;
            }
        }
    }

    TextureIdentity identity;
    bool hasIdentity = false;
    if (base) {
        hasIdentity = TextureIdentityRegistry::Instance().ByD3DTexture(
            static_cast<IDirect3DTexture9*>(base), identity);
    }

    MaterialCatalog::IdentityMatch match;
    const MaterialDefinition* material =
        m_materials && hasIdentity ? m_materials->FindByIdentity(identity, &match) : nullptr;
    if (!material && hasIdentity && !match.excluded && m_config.useDefaultMaterial &&
        m_materials) {
        material = &m_materials->DefaultMaterial();
        match.keyType = "default";
        match.keyValue = material->identityKey;
        match.material = material;
    }
    if (material) {
        TextureIdentityRegistry::Instance().NoteDraw(identity, m_drawCounter);
        ++m_stats.materialMatched;
    }

    int confidence = 0;
    const UiClass classification = ClassifyDirectDraw(
        primitiveType, vertexCount, hasIdentity ? &identity : nullptr, material, &confidence);
    if (hasIdentity) {
        TextureIdentityRegistry::Instance().NoteUsage(identity, m_drawCounter,
                                                      static_cast<int>(classification));
    }
    switch (classification) {
    case UiClass::Confirmed:
        ++m_stats.confirmed;
        break;
    case UiClass::Probable:
        ++m_stats.probable;
        break;
    case UiClass::Unknown:
        ++m_stats.unknown;
        break;
    case UiClass::NonUi:
    default:
        ++m_stats.nonUi;
        break;
    }

    const bool customShader = m_hasVertexShader || m_hasPixelShader;
    if (classification == UiClass::Confirmed || classification == UiClass::Probable) {
        ++m_stats.unsupportedDirectUi;
    }
    LogDirectDraw(classification, confidence, primitiveType, vertexCount,
                  hasIdentity ? &identity : nullptr, material, match.keyType, match.keyValue,
                  customShader, false, "unsupported-direct-d3d", indexed, up, vertexStride);
}

bool UiDetection::TryRenderDirectUp(D3DPRIMITIVETYPE primitiveType, int vertexCount,
                                    const void* vertexData, UINT vertexStride, bool indexed,
                                    const void* indexData, D3DFORMAT indexFormat, int indexCount,
                                    bool vertexBuffer, bool probeOnly, UINT indexedMinVertex,
                                    bool dataIsCompact) {
    m_lastDirectReject = nullptr;
    m_lastRejectStage = -1;
    m_lastRejectColorOp = 0;
    m_lastRejectAlphaOp = 0;
    if (!m_config.applyDirect3D || !m_device || !vertexData || vertexCount <= 0) {
        m_lastDirectReject = m_config.applyDirect3D ? "invalid-draw" : "apply-off";
        return false;
    }
    if (Im2DHook::CaptureActive()) {
        m_lastDirectReject = "capture";
        return false;
    }
    if (FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause || CTimer::m_CodePause) {
        m_lastDirectReject = "mode";
        return false;
    }
    if (m_hasVertexShader || m_hasPixelShader) {
        m_lastDirectReject = "shader";
        return false;
    }
    if (m_config.requireBackbufferForDirect) {
        if (!m_backBuffer || m_renderTargets[0] != m_backBuffer) {
            m_lastDirectReject = "render-target";
            return false;
        }
        if (m_renderTargets[1] || m_renderTargets[2] || m_renderTargets[3]) {
            m_lastDirectReject = "mrt";
            return false;
        }
    }
    UINT requiredStride = sizeof(RwIm2DVertex);
    const bool layoutCompatible =
        m_hasVertexDeclaration ? m_vertexLayout.convertible : m_fvfLayout.valid;
    if (!m_hasVertexDeclaration) {
        requiredStride = m_fvfLayout.requiredStride;
    }
    if (!layoutCompatible) {
        m_lastDirectReject = "layout";
        return false;
    }
    if (dataIsCompact) {
        if (vertexStride != sizeof(RwIm2DVertex)) {
            m_lastDirectReject = "stride";
            return false;
        }
    } else if (vertexStride < requiredStride || !LayoutFitsStride(vertexStride)) {
        m_lastDirectReject = "stride";
        return false;
    }
    if (!m_textures[0]) {
        m_lastDirectReject = "no-texture";
        return false;
    }
    for (DWORD stage = 1; stage < 16; ++stage) {
        if (!m_textures[stage]) {
            continue;
        }
        if (stage >= 8) {
            // D3D9 fixed-function texture stages are 0..7. Stages 8..15 are
            // shader samplers and cannot affect a no-shader draw, so they are
            // harmless stale bindings here.
            continue;
        }
        // Extra bound textures are safe to ignore only when their fixed-function
        // color/alpha operation is explicitly disabled. A stale or active mask
        // stage must remain on the original draw.
        if (m_textureStageColorOp[stage] != D3DTOP_DISABLE ||
            m_textureStageAlphaOp[stage] != D3DTOP_DISABLE) {
            m_lastDirectReject = "extra-stage";
            m_lastRejectStage = static_cast<int>(stage);
            m_lastRejectColorOp = m_textureStageColorOp[stage];
            m_lastRejectAlphaOp = m_textureStageAlphaOp[stage];
            return false;
        }
    }
    if (indexed &&
        ((indexFormat != D3DFMT_INDEX16 && indexFormat != D3DFMT_INDEX32) || !indexData ||
         indexCount <= 0 ||
         (primitiveType != D3DPT_TRIANGLELIST && primitiveType != D3DPT_TRIANGLESTRIP &&
          primitiveType != D3DPT_TRIANGLEFAN))) {
        m_lastDirectReject = "index";
        return false;
    }
    if (indexed && primitiveType == D3DPT_TRIANGLELIST && (indexCount % 3) != 0) {
        m_lastDirectReject = "index";
        return false;
    }
    RwPrimitiveType rwPrimitive = rwPRIMTYPETRILIST;
    if (!ToRwPrimitive(primitiveType, rwPrimitive)) {
        m_lastDirectReject = "primitive";
        return false;
    }

    m_lastStageMask = 0;
    for (DWORD stage = 0; stage < 16; ++stage) {
        if (m_textures[stage]) {
            m_lastStageMask |= (1u << stage);
        }
    }
    auto* texture = static_cast<IDirect3DTexture9*>(m_textures[0]);
    TextureIdentity identity;
    // The cached pointer is only a lookup key. Never call D3D9 from a draw hook.
    if (!TextureIdentityRegistry::Instance().ByD3DTexture(texture, identity)) {
        m_lastDirectReject = "identity";
        return false;
    }
    MaterialCatalog::IdentityMatch match;
    const MaterialDefinition* material =
        m_materials ? m_materials->FindByIdentity(identity, &match) : nullptr;
    if (!material && !match.excluded && m_config.useDefaultMaterial && m_materials) {
        material = &m_materials->DefaultMaterial();
        match.keyType = "default";
        match.keyValue = material->identityKey;
        match.material = material;
    }
    if (!material || !material->pbrEnabled) {
        m_lastDirectReject = "material";
        return false;
    }

    int confidence = 0;
    const UiClass classification =
        ClassifyDirectDraw(static_cast<int>(primitiveType), vertexCount, &identity, material,
                           &confidence);
    if (classification != UiClass::Confirmed && classification != UiClass::Probable) {
        m_lastDirectReject = "classification";
        return false;
    }
    if (probeOnly) {
        m_lastDirectReject = nullptr;
        return true;
    }

    TxdRegistry::TextureInfo info;
    info.d3dTexture = texture;
    info.txdName = identity.txdName;
    info.textureName = identity.textureName;
    const void* effectiveVertexData = vertexData;
    if (indexed && indexedMinVertex > 0) {
        effectiveVertexData =
            static_cast<const std::uint8_t*>(effectiveVertexData) +
            static_cast<std::size_t>(indexedMinVertex) * vertexStride;
    }
    auto* vertices = reinterpret_cast<RwIm2DVertex*>(const_cast<void*>(effectiveVertexData));
    std::vector<RwIm2DVertex> compactVertices;
    if (!dataIsCompact &&
        (vertexStride != sizeof(RwIm2DVertex) ||
         (m_hasVertexDeclaration && !m_vertexLayout.valid))) {
        compactVertices.resize(static_cast<std::size_t>(vertexCount));
        const auto* source = static_cast<const std::uint8_t*>(effectiveVertexData);
        for (int i = 0; i < vertexCount; ++i) {
            const void* row = source + static_cast<std::size_t>(i) * vertexStride;
            ReadUiVertex(row, &compactVertices[static_cast<std::size_t>(i)]);
        }
        vertices = compactVertices.data();
    }
    const unsigned short* indices = nullptr;
    std::vector<unsigned short> convertedIndices;
    if (indexed) {
        if (!NormalizeUiIndices(indexData, indexFormat == D3DFMT_INDEX32,
                                static_cast<std::size_t>(indexCount), indexedMinVertex,
                                static_cast<std::uint32_t>(vertexCount), convertedIndices)) {
            m_lastDirectReject = "index-range";
            return false;
        }
        if (primitiveType != D3DPT_TRIANGLELIST) {
            std::vector<unsigned short> expanded;
            if (!ExpandUiTriangles(convertedIndices, primitiveType, expanded)) {
                m_lastDirectReject = "index-primitive";
                return false;
            }
            convertedIndices.swap(expanded);
            indexCount = static_cast<int>(convertedIndices.size());
            rwPrimitive = rwPRIMTYPETRILIST;
        }
        indices = convertedIndices.data();
    }

    struct KnownScope {
        KnownScope() { Im2DHook::SetKnownUiActive(true); }
        ~KnownScope() { Im2DHook::SetKnownUiActive(false); }
        KnownScope(const KnownScope&) = delete;
        KnownScope& operator=(const KnownScope&) = delete;
    } knownScope;
    const bool applied = Im2DHook::Instance().RenderDirect(
        info, *material, vertices, vertexCount, rwPrimitive, indices, indexCount);
    if (!applied) {
        m_lastDirectReject = "render-failed";
        return false;
    }
    m_lastDirectReject = nullptr;

    ++m_drawCounter;
    ++m_stats.draws;
    ++m_stats.materialMatched;
    ++m_stats.directApplied;
    if (classification == UiClass::Confirmed) {
        ++m_stats.confirmed;
    } else {
        ++m_stats.probable;
    }
    TextureIdentityRegistry::Instance().NoteDraw(identity, m_drawCounter);
    TextureIdentityRegistry::Instance().NoteUsage(identity, m_drawCounter,
                                                  static_cast<int>(classification));
    LogDirectDraw(classification, confidence, static_cast<int>(primitiveType), vertexCount,
                  &identity, material, match.keyType, match.keyValue, false, true,
                  "direct-fixed-function-adapter", indexed, !vertexBuffer, vertexStride);
    return true;
}

bool UiDetection::TryRenderDirectVertexBuffer(D3DPRIMITIVETYPE primitiveType, UINT startVertex,
                                              UINT primitiveCount) {
    m_lastDirectReject = nullptr;
    m_lastRejectStage = -1;
    m_lastRejectColorOp = 0;
    m_lastRejectAlphaOp = 0;
    if (!m_config.applyDirect3D || !m_config.applyDirectVertexBuffer) {
        m_lastDirectReject = m_config.applyDirectVertexBuffer ? "apply-off" : "vb-off";
        return false;
    }
    if (!m_streams[0].buffer) {
        m_lastDirectReject = "no-stream";
        return false;
    }
    for (DWORD stream = 1; stream < 16; ++stream) {
        if (m_streams[stream].buffer) {
            m_lastDirectReject = "multi-stream";
            return false;
        }
    }
    UINT requiredStride = sizeof(RwIm2DVertex);
    const bool layoutCompatible =
        m_hasVertexDeclaration ? m_vertexLayout.convertible : m_fvfLayout.valid;
    if (!m_hasVertexDeclaration) {
        requiredStride = m_fvfLayout.requiredStride;
    }
    if (!layoutCompatible) {
        m_lastDirectReject = "layout";
        return false;
    }
    if (m_streams[0].stride < requiredStride || !LayoutFitsStride(m_streams[0].stride)) {
        m_lastDirectReject = "stride";
        return false;
    }
    const int vertexCount = PrimitiveVertexCount(primitiveType, primitiveCount);
    if (vertexCount <= 0) {
        m_lastDirectReject = "vertex-count";
        return false;
    }

    // Run every cheap state/material/classification check before locking the
    // vertex buffer. Most non-UI vertex-buffer draws reject here.
    RwIm2DVertex probeVertex{};
    if (!TryRenderDirectUp(primitiveType, vertexCount, &probeVertex, m_streams[0].stride, false,
                           nullptr, D3DFMT_UNKNOWN, 0, true, true)) {
        return false;
    }

    const StreamState& stream = m_streams[0];
    const std::uint64_t byteOffset =
        static_cast<std::uint64_t>(stream.offset) +
        static_cast<std::uint64_t>(startVertex) * stream.stride;
    const std::uint64_t byteSize =
        static_cast<std::uint64_t>(vertexCount) * stream.stride;
    if (byteOffset > UINT_MAX || byteSize > UINT_MAX ||
        byteOffset + byteSize > stream.size) {
        m_lastDirectReject = "buffer-range";
        return false;
    }

    void* locked = nullptr;
    if (FAILED(stream.buffer->Lock(static_cast<UINT>(byteOffset), static_cast<UINT>(byteSize),
                                   &locked, D3DLOCK_READONLY)) ||
        !locked) {
        m_lastDirectReject = "lock-failed";
        return false;
    }
    std::vector<RwIm2DVertex> vertices(static_cast<std::size_t>(vertexCount));
    const auto* source = static_cast<const std::uint8_t*>(locked);
    for (int i = 0; i < vertexCount; ++i) {
        ReadUiVertex(source + static_cast<std::size_t>(i) * stream.stride,
                     &vertices[static_cast<std::size_t>(i)]);
    }
    stream.buffer->Unlock();

    return TryRenderDirectUp(primitiveType, vertexCount, vertices.data(), sizeof(RwIm2DVertex),
                             false, nullptr, D3DFMT_UNKNOWN, 0, true, false, 0, true);
}

bool UiDetection::TryRenderDirectIndexedVertexBuffer(
    D3DPRIMITIVETYPE primitiveType, INT baseVertexIndex, UINT minVertexIndex, UINT numVertices,
    UINT startIndex, UINT primitiveCount) {
    m_lastDirectReject = nullptr;
    m_lastRejectStage = -1;
    m_lastRejectColorOp = 0;
    m_lastRejectAlphaOp = 0;
    if (!m_config.applyDirect3D || !m_config.applyDirectVertexBuffer) {
        m_lastDirectReject = m_config.applyDirectVertexBuffer ? "apply-off" : "vb-off";
        return false;
    }
    if (!m_indexBuffer) {
        m_lastDirectReject = "no-indices";
        return false;
    }
    if (m_indexFormat != D3DFMT_INDEX16 && m_indexFormat != D3DFMT_INDEX32) {
        m_lastDirectReject = "index-format";
        return false;
    }
    if (primitiveType != D3DPT_TRIANGLELIST && primitiveType != D3DPT_TRIANGLESTRIP &&
        primitiveType != D3DPT_TRIANGLEFAN) {
        m_lastDirectReject = "index-primitive";
        return false;
    }
    if (baseVertexIndex < 0 || numVertices == 0 || primitiveCount == 0) {
        m_lastDirectReject = "index-range";
        return false;
    }
    if (!m_streams[0].buffer) {
        m_lastDirectReject = "no-stream";
        return false;
    }
    for (DWORD stream = 1; stream < 16; ++stream) {
        if (m_streams[stream].buffer) {
            m_lastDirectReject = "multi-stream";
            return false;
        }
    }
    UINT requiredStride = sizeof(RwIm2DVertex);
    const bool layoutCompatible =
        m_hasVertexDeclaration ? m_vertexLayout.convertible : m_fvfLayout.valid;
    if (!m_hasVertexDeclaration) {
        requiredStride = m_fvfLayout.requiredStride;
    }
    if (!layoutCompatible) {
        m_lastDirectReject = "layout";
        return false;
    }
    if (m_streams[0].stride < requiredStride || !LayoutFitsStride(m_streams[0].stride)) {
        m_lastDirectReject = "stride";
        return false;
    }

    std::size_t indexCount = UiPrimitiveIndexCount(primitiveType, primitiveCount);
    if (indexCount == 0) {
        m_lastDirectReject = "index-primitive";
        return false;
    }
    const UINT indexElementSize = m_indexFormat == D3DFMT_INDEX32 ? 4u : 2u;
    const std::uint64_t indexByteOffset =
        static_cast<std::uint64_t>(startIndex) * indexElementSize;
    const std::uint64_t indexByteSize = indexCount * indexElementSize;
    if (indexCount > INT_MAX || indexByteOffset > UINT_MAX || indexByteSize > UINT_MAX ||
        indexByteOffset + indexByteSize > m_indexBufferSize) {
        m_lastDirectReject = "buffer-range";
        return false;
    }

    // TryRenderDirectUp's indexed precheck needs pointers; this tiny probe
    // array is not dereferenced when probeOnly is true.
    RwIm2DVertex probeVertex{};
    const unsigned short probeIndices[3] = {0, 1, 2};
    if (!TryRenderDirectUp(primitiveType, static_cast<int>(numVertices), &probeVertex,
                           m_streams[0].stride, true, probeIndices, m_indexFormat,
                           static_cast<int>(indexCount), true, true)) {
        return false;
    }

    const std::uint64_t vertexBase =
        static_cast<std::uint64_t>(baseVertexIndex) + minVertexIndex;
    const std::uint64_t vertexByteOffset =
        static_cast<std::uint64_t>(m_streams[0].offset) + vertexBase * m_streams[0].stride;
    const std::uint64_t vertexByteSize =
        static_cast<std::uint64_t>(numVertices) * m_streams[0].stride;
    if (vertexByteOffset > UINT_MAX || vertexByteSize > UINT_MAX ||
        vertexByteOffset + vertexByteSize > m_streams[0].size) {
        m_lastDirectReject = "buffer-range";
        return false;
    }

    void* lockedIndices = nullptr;
    if (FAILED(m_indexBuffer->Lock(static_cast<UINT>(indexByteOffset),
                                   static_cast<UINT>(indexByteSize), &lockedIndices,
                                   D3DLOCK_READONLY)) ||
        !lockedIndices) {
        m_lastDirectReject = "lock-failed";
        return false;
    }
    std::vector<unsigned short> indices;
    const bool indicesValid =
        NormalizeUiIndices(lockedIndices, m_indexFormat == D3DFMT_INDEX32,
                           indexCount, minVertexIndex, numVertices, indices);
    m_indexBuffer->Unlock();
    if (!indicesValid) {
        m_lastDirectReject = "index-range";
        return false;
    }
    if (primitiveType != D3DPT_TRIANGLELIST) {
        std::vector<unsigned short> expanded;
        if (!ExpandUiTriangles(indices, primitiveType, expanded)) {
            m_lastDirectReject = "index-primitive";
            return false;
        }
        indices.swap(expanded);
        indexCount = indices.size();
    }

    void* lockedVertices = nullptr;
    if (FAILED(m_streams[0].buffer->Lock(static_cast<UINT>(vertexByteOffset),
                                         static_cast<UINT>(vertexByteSize), &lockedVertices,
                                         D3DLOCK_READONLY)) ||
        !lockedVertices) {
        m_lastDirectReject = "lock-failed";
        return false;
    }
    std::vector<RwIm2DVertex> vertices(static_cast<std::size_t>(numVertices));
    const auto* vertexSource = static_cast<const std::uint8_t*>(lockedVertices);
    for (UINT i = 0; i < numVertices; ++i) {
        ReadUiVertex(vertexSource + static_cast<std::size_t>(i) * m_streams[0].stride,
                     &vertices[static_cast<std::size_t>(i)]);
    }
    m_streams[0].buffer->Unlock();

    return TryRenderDirectUp(D3DPT_TRIANGLELIST, static_cast<int>(numVertices), vertices.data(),
                             sizeof(RwIm2DVertex), true, indices.data(), D3DFMT_INDEX16,
                             static_cast<int>(indexCount), true, false, 0, true);
}

bool UiDetection::ShouldLog(UiClass classification) const {
    if (!m_config.log) {
        return false;
    }
    switch (classification) {
    case UiClass::Confirmed:
        return m_config.logConfirmed;
    case UiClass::Probable:
        return m_config.logProbable;
    case UiClass::Unknown:
        return m_config.logUnknown;
    case UiClass::NonUi:
    default:
        return m_config.logNonUi;
    }
}

bool UiDetection::AllowLogNow() {
    if (!m_config.log) {
        return false;
    }
    const std::uint64_t second = GetTickCount64() / 1000;
    if (second != m_logSecond) {
        m_logSecond = second;
        m_logsThisSecond = 0;
    }
    if (m_logsThisSecond >= static_cast<unsigned int>(std::max(m_config.maxLogsPerSecond, 1))) {
        return false;
    }
    ++m_logsThisSecond;
    return true;
}

void UiDetection::LogIm2DDraw(const TextureIdentity& identity, const MaterialDefinition* material,
                              int primitiveType, int vertexCount, bool applied) {
    ++m_drawCounter;
    TextureIdentityRegistry::Instance().NoteDraw(identity, m_drawCounter);
    TextureIdentityRegistry::Instance().NoteUsage(identity, m_drawCounter,
                                                  static_cast<int>(UiClass::Confirmed));
    ++m_stats.im2dConfirmed;
    if (!ShouldLog(UiClass::Confirmed) || !AllowLogNow()) {
        return;
    }
    std::ostringstream line;
    line << "UI2D class=Confirmed conf=100 prim=" << primitiveType
         << " verts=" << vertexCount << " applied=" << (applied ? 1 : 0);
    if (m_config.logTextures) {
        line << " identity={" << DescribeIdentity(&identity) << "}";
    }
    if (m_config.logMaterials) {
        line << " material=";
        if (material) {
            line << (material->directory.empty() ? material->identityKey
                                                 : PathToUtf8(material->directory))
                 << " key=" << material->identityKey;
        } else {
            line << "none";
        }
    }
    Log::Info("%s", line.str().c_str());
}

void UiDetection::LogDirectDraw(UiClass classification, int confidence, int primitiveType,
                                int vertexCount, const TextureIdentity* identity,
                                const MaterialDefinition* material, const std::string& matchType,
                                const std::string& matchValue, bool customShader, bool applied,
                                const char* result, bool indexed, bool up,
                                UINT vertexStride) {
    if (!ShouldLog(classification) || !AllowLogNow()) {
        return;
    }
    const char* drawKind = up ? (indexed ? "indexed-up" : "up")
                              : (indexed ? "indexed-vb" : "vb");
    const char* targetKind = !m_renderTargets[0]
                                 ? "none"
                                 : (m_backBuffer && m_renderTargets[0] == m_backBuffer
                                        ? "backbuffer"
                                        : "offscreen");
    const bool extraRenderTarget =
        m_renderTargets[1] || m_renderTargets[2] || m_renderTargets[3];
    unsigned int extraActiveStages = 0;
    for (DWORD stage = 1; stage < 8; ++stage) {
        if (m_textures[stage] &&
            (m_textureStageColorOp[stage] != D3DTOP_DISABLE ||
             m_textureStageAlphaOp[stage] != D3DTOP_DISABLE)) {
            extraActiveStages |= (1u << stage);
        }
    }
    std::ostringstream line;
    line << "UIDraw id=" << m_drawCounter << " class=" << ToString(classification)
         << " conf=" << confidence << " draw=" << drawKind
         << " stride=" << vertexStride
         << " stages=0x" << std::hex << m_lastStageMask
         << " extraActive=0x" << extraActiveStages << std::dec
         << " prim=" << primitiveType << " verts=" << vertexCount
         << " vs=" << (m_hasVertexShader ? 1 : 0) << " ps=" << (m_hasPixelShader ? 1 : 0)
         << " z=" << (m_renderStates[D3DRS_ZENABLE] != 0 ? 1 : 0)
         << " zw=" << (m_renderStates[D3DRS_ZWRITEENABLE] != 0 ? 1 : 0)
         << " blend=" << (m_renderStates[D3DRS_ALPHABLENDENABLE] != 0 ? 1 : 0)
         << " ortho=" << (m_hasProjection && std::fabs(m_projection._44 - 1.0f) < 0.05f ? 1 : 0)
         << " decl=" << (m_hasVertexDeclaration ? 1 : 0)
         << " declLayout=" << (m_vertexLayout.valid ? 1 : 0)
         << " declConvertible=" << (m_vertexLayout.convertible ? 1 : 0);
    if (m_hasVertexDeclaration && !m_vertexLayout.convertible) {
        line << " declDesc="
             << (m_vertexDeclarationDesc.empty() ? "unknown" : m_vertexDeclarationDesc);
    }
    line << " fvf=0x" << std::hex << m_fvf << std::dec
         << " viewport=" << m_viewport.Width << "x" << m_viewport.Height
         << " scissor=" << m_scissor.left << "," << m_scissor.top << "," << m_scissor.right << ","
         << m_scissor.bottom
         << " rt=" << targetKind
         << " mrt=" << (extraRenderTarget ? 1 : 0)
         << " customShader=" << (customShader ? 1 : 0)
         << " applied=" << (applied ? 1 : 0)
         << " result=" << (result ? result : "unknown");
    if (m_lastDirectReject) {
        line << " reject=" << m_lastDirectReject;
        if (m_lastRejectStage >= 0) {
            line << " rejectStage=" << m_lastRejectStage
                 << " rejectColorOp=" << m_lastRejectColorOp
                 << " rejectAlphaOp=" << m_lastRejectAlphaOp;
        }
    }
    if (m_config.logTextures) {
        line << " identity={" << DescribeIdentity(identity) << "}";
    }
    if (m_config.logMaterials) {
        if (material) {
            line << " material="
                 << (material->directory.empty() ? material->identityKey
                                                 : PathToUtf8(material->directory));
        } else {
            line << " material=none";
        }
        if (!matchType.empty()) {
            line << " match=" << matchType << ":" << matchValue;
        }
    }
    Log::Info("%s", line.str().c_str());
}

} // namespace uipbr
