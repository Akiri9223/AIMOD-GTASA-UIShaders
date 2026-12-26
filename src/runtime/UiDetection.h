#pragma once

#include "config/Config.h"

#include <d3d9.h>
#include <windows.h>

#include <cstdint>
#include <string>

namespace uipbr {

class MaterialCatalog;
struct TextureIdentity;
struct MaterialDefinition;

enum class UiClass {
    NonUi = 0,
    Unknown,
    Probable,
    Confirmed,
};

const char* ToString(UiClass value);

struct UiDetectionStats {
    std::uint64_t draws = 0;
    std::uint64_t confirmed = 0;
    std::uint64_t probable = 0;
    std::uint64_t unknown = 0;
    std::uint64_t nonUi = 0;
    std::uint64_t im2dConfirmed = 0;
    std::uint64_t materialMatched = 0;
    std::uint64_t unsupportedDirectUi = 0;
    std::uint64_t directApplied = 0;
    std::uint64_t skippedInternal = 0;
};

// Optional D3D9 state monitor for runtime UI classification and debug
// inspection. It never replaces arbitrary D3D9 draws; only the deterministic
// RenderWare Im2D path is eligible for the PBR shader. Direct D3D draws are
// classified and logged, and are left untouched when a custom shader/vertex
// contract is present.
class UiDetection {
public:
    static UiDetection& Instance();

    bool Initialize(IDirect3DDevice9* device, const UiConfig& config,
                    const MaterialCatalog* materials);
    void Shutdown();
    void OnDeviceLost();

    void LogIm2DDraw(const TextureIdentity& identity, const MaterialDefinition* material,
                     int primitiveType, int vertexCount, bool applied);

    // Fixed-function D3D9 UI adapter. Returns true when this draw was replaced by
    // UI PBR; otherwise the caller must execute the original Draw* function.
    bool TryRenderDirectUp(D3DPRIMITIVETYPE primitiveType, int vertexCount,
                           const void* vertexData, UINT vertexStride, bool indexed,
                           const void* indexData, D3DFORMAT indexFormat, int indexCount,
                           bool vertexBuffer = false, bool probeOnly = false,
                           UINT indexedMinVertex = 0, bool dataIsCompact = false);

    // Phase 6: CPU-safe fixed-function vertex-buffer adaptation. These lock
    // and copy only after all cheap classification/material checks pass. A
    // failed lock or unsupported range falls back to the original draw.
    bool TryRenderDirectVertexBuffer(D3DPRIMITIVETYPE primitiveType, UINT startVertex,
                                     UINT primitiveCount);
    bool TryRenderDirectIndexedVertexBuffer(D3DPRIMITIVETYPE primitiveType,
                                            INT baseVertexIndex, UINT minVertexIndex,
                                            UINT numVertices, UINT startIndex,
                                            UINT primitiveCount);

    IDirect3DDevice9* Device() const { return m_device; }
    const UiDetectionStats& Stats() const { return m_stats; }
    bool Installed() const { return m_installed; }
    bool LoggingEnabled() const { return m_config.log; }
    void OnStateBlockApplied();

    // Internal callbacks used by D3D9 hooks.
    void OnSetTexture(DWORD stage, IDirect3DBaseTexture9* texture);
    void OnSetRenderState(D3DRENDERSTATETYPE state, DWORD value);
    void OnSetViewport(const D3DVIEWPORT9* viewport);
    void OnSetScissorRect(const RECT* rect);
    void OnSetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix);
    void OnSetFVF(DWORD fvf);
    void OnSetVertexDeclaration(IDirect3DVertexDeclaration9* declaration);
    void OnSetVertexShader(IDirect3DVertexShader9* shader);
    void OnSetPixelShader(IDirect3DPixelShader9* shader);
    void OnSetStreamSource(UINT stream, IDirect3DVertexBuffer9* data, UINT offset, UINT stride);
    void OnSetIndices(IDirect3DIndexBuffer9* indices);
    void OnSetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value);
    void OnSetRenderTarget(DWORD index, IDirect3DSurface9* surface);
    void OnSetDepthStencilSurface(IDirect3DSurface9* surface);
    void OnCreateTexture(IDirect3DTexture9* texture, const D3DSURFACE_DESC& desc);
    void OnDraw(int primitiveType, int vertexCount, bool indexed, bool up, UINT vertexStride);
    void OnTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE state, DWORD value);

private:
    UiDetection() = default;

    struct FvfLayout {
        bool valid = false;
        std::uint32_t colorOffset = 0;
        std::uint32_t texcoordOffset = 0;
        std::uint32_t requiredStride = 0;
    };

    UiClass ClassifyDirectDraw(int primitiveType, int vertexCount,
                               const TextureIdentity* identity,
                               const MaterialDefinition* material, int* outConfidence) const;
    void RefreshStateFromDevice();
    bool LayoutFitsStride(UINT stride) const;
    static bool ParseUiFvf(DWORD fvf, FvfLayout* out);
    void ReadUiVertex(const void* source, void* out) const;
    void LogDirectDraw(UiClass classification, int confidence, int primitiveType,
                       int vertexCount, const TextureIdentity* identity,
                       const MaterialDefinition* material, const std::string& matchType,
                       const std::string& matchValue, bool customShader, bool applied,
                       const char* result, bool indexed, bool up, UINT vertexStride);
    bool ShouldLog(UiClass classification) const;
    bool AllowLogNow();

    IDirect3DDevice9* m_device = nullptr;
    const MaterialCatalog* m_materials = nullptr;
    UiConfig m_config{};
    UiDetectionStats m_stats{};
    bool m_installed = false;

    std::uint64_t m_drawCounter = 0;
    std::uint64_t m_logSecond = 0;
    unsigned int m_logsThisSecond = 0;

    IDirect3DBaseTexture9* m_textures[16]{};
    bool m_hasVertexShader = false;
    bool m_hasPixelShader = false;
    struct VertexLayout {
        bool valid = false;
        bool convertible = false;
        bool positionT = false;
        bool diffuse = false;
        bool texcoord0 = false;
        std::uint32_t positionOffset = 0;
        std::uint32_t colorOffset = 0;
        std::uint32_t texcoordOffset = 0;
    };

    DWORD m_renderStates[256]{};
    DWORD m_fvf = 0;
    FvfLayout m_fvfLayout{};
    bool m_hasVertexDeclaration = false;
    VertexLayout m_vertexLayout{};
    std::string m_vertexDeclarationDesc;
    D3DVIEWPORT9 m_viewport{};
    RECT m_scissor{};
    D3DMATRIX m_projection{};
    DWORD m_textureStageColorOp[8]{};
    DWORD m_textureStageAlphaOp[8]{};
    DWORD m_samplerStates[16][14]{};
    IDirect3DSurface9* m_renderTargets[4]{};
    IDirect3DSurface9* m_depthSurface = nullptr;
    IDirect3DSurface9* m_backBuffer = nullptr;
    unsigned int m_lastStageMask = 0;
    const char* m_lastDirectReject = nullptr;
    int m_lastRejectStage = -1;
    DWORD m_lastRejectColorOp = 0;
    DWORD m_lastRejectAlphaOp = 0;
    bool m_hasProjection = false;
    struct StreamState {
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0;
        UINT stride = 0;
        UINT size = 0;
    };
    StreamState m_streams[16]{};
    IDirect3DIndexBuffer9* m_indexBuffer = nullptr;
    D3DFORMAT m_indexFormat = D3DFMT_UNKNOWN;
    UINT m_indexBufferSize = 0;
    bool m_hasStream = false;
    bool m_hasIndices = false;
};

} // namespace uipbr
