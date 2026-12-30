#pragma once

#include <d3d9.h>
#include <windows.h>

namespace uipbr {

class D3DContext {
public:
    static D3DContext& Instance();

    bool Initialize();
    void OnDeviceLost();
    bool OnDeviceReset();
    void Shutdown();

    IDirect3DDevice9* Device() const { return m_device; }
    IDirect3DStateBlock9* StateBlock() const { return m_stateBlock; }
    bool Ready() const { return m_device != nullptr && m_stateBlock != nullptr; }
    bool SupportsPixelShader3() const { return m_supportsPS3; }

    // Copies the current game backbuffer to a shader-readable color texture
    // once per frame (before UI drawing). Refraction samples this snapshot, not
    // the backbuffer it is currently rendering into.
    bool CaptureBackbuffer();
    bool CaptureWorldBackbuffer();
    IDirect3DTexture9* SceneColorTexture() const { return m_sceneColorTexture; }
    bool SceneColorValid() const { return m_sceneColorValid; }
    int SceneColorWidth() const { return m_sceneColorWidth; }
    int SceneColorHeight() const { return m_sceneColorHeight; }
    IDirect3DTexture9* WorldColorTexture() const { return m_worldColorTexture; }
    bool WorldColorValid() const { return m_worldColorValid; }

    // Captures/restores the complete D3D9 state around a custom draw. A failed
    // capture means the caller must use the original RenderWare draw path.
    class StateGuard {
    public:
        explicit StateGuard(D3DContext& context) : m_context(context) {}
        ~StateGuard();

        bool Capture();
        void Restore();
        bool Captured() const { return m_captured; }

    private:
        D3DContext& m_context;
        bool m_captured = false;
        IDirect3DVertexShader9* m_vertexShader = nullptr;
        IDirect3DPixelShader9* m_pixelShader = nullptr;
        IDirect3DBaseTexture9* m_textures[16]{};
        static constexpr int kRenderStateCount = 14;
        DWORD m_renderStateValues[kRenderStateCount]{};
        DWORD m_samplerSrgb[16]{};
        DWORD m_stage0ColorOp = 0;
        DWORD m_stage0ColorArg1 = 0;
        DWORD m_stage0AlphaOp = 0;
        DWORD m_stage0AlphaArg1 = 0;
    };

private:
    D3DContext() = default;

    void ReleaseSceneColor();
    void ReleaseWorldColor();

    IDirect3DDevice9* m_device = nullptr;
    IDirect3DStateBlock9* m_stateBlock = nullptr;
    bool m_supportsPS3 = false;

    IDirect3DTexture9* m_sceneColorTexture = nullptr;
    IDirect3DSurface9* m_sceneColorSurface = nullptr;
    int m_sceneColorWidth = 0;
    int m_sceneColorHeight = 0;
    D3DFORMAT m_sceneColorFormat = D3DFMT_UNKNOWN;
    bool m_sceneColorValid = false;

    // World-only snapshot captured before HUD/UI drawing. RefractUI=0 uses
    // this immutable source instead of the per-draw UI-composite backbuffer.
    IDirect3DTexture9* m_worldColorTexture = nullptr;
    IDirect3DSurface9* m_worldColorSurface = nullptr;
    bool m_worldColorValid = false;
};

} // namespace uipbr
