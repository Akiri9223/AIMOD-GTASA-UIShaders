#include "graphics/D3DContext.h"

#include "common/Log.h"

#include <RenderWare.h>

namespace uipbr {

D3DContext& D3DContext::Instance() {
    static D3DContext context;
    return context;
}

bool D3DContext::Initialize() {
    if (Ready()) {
        return true;
    }

    m_device = static_cast<IDirect3DDevice9*>(RwD3D9GetCurrentD3DDevice());
    if (!m_device) {
        Log::Error("D3D9 device is not available");
        return false;
    }

    D3DCAPS9 caps{};
    if (FAILED(m_device->GetDeviceCaps(&caps))) {
        Log::Error("IDirect3DDevice9::GetDeviceCaps failed");
        m_device = nullptr;
        return false;
    }
    m_supportsPS3 = caps.PixelShaderVersion >= D3DPS_VERSION(3, 0);
    if (!m_supportsPS3) {
        Log::Error("pixel shader 3.0 is required (device reports 0x%08X)",
                   static_cast<unsigned int>(caps.PixelShaderVersion));
        m_device = nullptr;
        return false;
    }

    if (FAILED(m_device->CreateStateBlock(D3DSBT_ALL, &m_stateBlock))) {
        Log::Error("IDirect3DDevice9::CreateStateBlock(D3DSBT_ALL) failed");
        m_stateBlock = nullptr;
        m_device = nullptr;
        return false;
    }

    Log::Info("D3D9 device ready: deviceType=%u, PS=0x%04X",
              static_cast<unsigned int>(caps.DeviceType),
              static_cast<unsigned int>(caps.PixelShaderVersion));
    return true;
}

void D3DContext::OnDeviceLost() {
    ReleaseSceneColor();
    if (m_stateBlock) {
        m_stateBlock->Release();
        m_stateBlock = nullptr;
    }
    m_device = nullptr;
    m_supportsPS3 = false;
}

void D3DContext::ReleaseWorldColor() {
    if (m_worldColorSurface) {
        m_worldColorSurface->Release();
        m_worldColorSurface = nullptr;
    }
    if (m_worldColorTexture) {
        m_worldColorTexture->Release();
        m_worldColorTexture = nullptr;
    }
    m_worldColorValid = false;
}

void D3DContext::ReleaseSceneColor() {
    ReleaseWorldColor();
    if (m_sceneColorSurface) {
        m_sceneColorSurface->Release();
        m_sceneColorSurface = nullptr;
    }
    if (m_sceneColorTexture) {
        m_sceneColorTexture->Release();
        m_sceneColorTexture = nullptr;
    }
    m_sceneColorWidth = 0;
    m_sceneColorHeight = 0;
    m_sceneColorFormat = D3DFMT_UNKNOWN;
    m_sceneColorValid = false;
}

bool D3DContext::CaptureBackbuffer() {
    m_sceneColorValid = false;
    if (!m_device) {
        return false;
    }

    IDirect3DSurface9* target = nullptr;
    if (FAILED(m_device->GetRenderTarget(0, &target)) || !target) {
        return false;
    }

    D3DSURFACE_DESC desc{};
    const HRESULT descResult = target->GetDesc(&desc);
    if (FAILED(descResult) || desc.Width == 0 || desc.Height == 0 ||
        desc.Format == D3DFMT_UNKNOWN) {
        target->Release();
        return false;
    }

    if (!m_sceneColorTexture || !m_sceneColorSurface || m_sceneColorWidth != desc.Width ||
        m_sceneColorHeight != desc.Height || m_sceneColorFormat != desc.Format) {
        ReleaseSceneColor();
        if (FAILED(m_device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET,
                                           desc.Format, D3DPOOL_DEFAULT, &m_sceneColorTexture,
                                           nullptr))) {
            target->Release();
            return false;
        }
        if (FAILED(m_sceneColorTexture->GetSurfaceLevel(0, &m_sceneColorSurface))) {
            ReleaseSceneColor();
            target->Release();
            return false;
        }
        m_sceneColorWidth = static_cast<int>(desc.Width);
        m_sceneColorHeight = static_cast<int>(desc.Height);
        m_sceneColorFormat = desc.Format;
    }

    const HRESULT copyResult =
        m_device->StretchRect(target, nullptr, m_sceneColorSurface, nullptr, D3DTEXF_NONE);
    target->Release();
    if (FAILED(copyResult)) {
        m_sceneColorValid = false;
        return false;
    }
    m_sceneColorValid = true;
    return true;
}

bool D3DContext::CaptureWorldBackbuffer() {
    m_worldColorValid = false;
    if (!CaptureBackbuffer()) {
        return false;
    }
    D3DSURFACE_DESC desc{};
    if (FAILED(m_sceneColorSurface->GetDesc(&desc)) || desc.Width == 0 || desc.Height == 0 ||
        desc.Format == D3DFMT_UNKNOWN) {
        return false;
    }
    if (!m_worldColorTexture || !m_worldColorSurface) {
        ReleaseWorldColor();
        if (FAILED(m_device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET,
                                           desc.Format, D3DPOOL_DEFAULT, &m_worldColorTexture,
                                           nullptr))) {
            return false;
        }
        if (FAILED(m_worldColorTexture->GetSurfaceLevel(0, &m_worldColorSurface))) {
            ReleaseWorldColor();
            return false;
        }
    }
    if (FAILED(m_device->StretchRect(m_sceneColorSurface, nullptr, m_worldColorSurface,
                                     nullptr, D3DTEXF_NONE))) {
        ReleaseWorldColor();
        return false;
    }
    m_worldColorValid = true;
    return true;
}

bool D3DContext::OnDeviceReset() {
    return Initialize();
}

void D3DContext::Shutdown() {
    OnDeviceLost();
}

D3DContext::StateGuard::~StateGuard() {
    if (m_captured) {
        Restore();
    }
}

bool D3DContext::StateGuard::Capture() {
    if (!m_context.m_stateBlock || !m_context.m_device) {
        return false;
    }
    if (FAILED(m_context.m_stateBlock->Capture())) {
        Log::Error("IDirect3DStateBlock9::Capture failed");
        return false;
    }
    // D3D9 state blocks do not reliably restore the currently bound vertex /
    // pixel shader object. Leaving the PBR ps_3_0 bound when GTA switches to a
    // menu or fixed-function UI can crash or corrupt the next draw.
    if (FAILED(m_context.m_device->GetVertexShader(&m_vertexShader))) {
        m_vertexShader = nullptr;
    }
    if (FAILED(m_context.m_device->GetPixelShader(&m_pixelShader))) {
        m_pixelShader = nullptr;
    }
    // StateBlock::Apply is not reliable for texture bindings on every D3D9
    // driver. Explicitly retain and restore all 16 stages so PBR auxiliary
    // maps never leak into subsequent game draws.
    for (DWORD stage = 0; stage < 16; ++stage) {
        IDirect3DBaseTexture9* texture = nullptr;
        if (FAILED(m_context.m_device->GetTexture(stage, &texture))) {
            texture = nullptr;
        }
        m_textures[stage] = texture;
    }
    // StateBlock::Apply is not reliable for every state category on every
    // driver. Save the fixed-function/SRGB/alpha state PBR modifies so HUD
    // brightness and opacity cannot leak into subsequent original draws.
    static constexpr D3DRENDERSTATETYPE kRenderStates[kRenderStateCount] = {
        D3DRS_LIGHTING,          D3DRS_FOGENABLE,       D3DRS_CULLMODE,
        D3DRS_SRGBWRITEENABLE,   D3DRS_ALPHATESTENABLE, D3DRS_ALPHABLENDENABLE,
        D3DRS_SRCBLEND,          D3DRS_DESTBLEND,       D3DRS_BLENDOP,
        D3DRS_ZENABLE,           D3DRS_ZWRITEENABLE,    D3DRS_STENCILENABLE,
        D3DRS_SCISSORTESTENABLE, D3DRS_COLORWRITEENABLE,
    };
    for (int i = 0; i < kRenderStateCount; ++i) {
        DWORD value = 0;
        if (SUCCEEDED(m_context.m_device->GetRenderState(kRenderStates[i], &value))) {
            m_renderStateValues[i] = value;
        }
    }
    for (DWORD stage = 0; stage < 16; ++stage) {
        DWORD value = 0;
        if (SUCCEEDED(m_context.m_device->GetSamplerState(stage, D3DSAMP_SRGBTEXTURE, &value))) {
            m_samplerSrgb[stage] = value;
        }
    }
    DWORD stageValue = 0;
    if (SUCCEEDED(m_context.m_device->GetTextureStageState(0, D3DTSS_COLOROP, &stageValue))) {
        m_stage0ColorOp = stageValue;
    }
    if (SUCCEEDED(m_context.m_device->GetTextureStageState(0, D3DTSS_COLORARG1, &stageValue))) {
        m_stage0ColorArg1 = stageValue;
    }
    if (SUCCEEDED(m_context.m_device->GetTextureStageState(0, D3DTSS_ALPHAOP, &stageValue))) {
        m_stage0AlphaOp = stageValue;
    }
    if (SUCCEEDED(m_context.m_device->GetTextureStageState(0, D3DTSS_ALPHAARG1, &stageValue))) {
        m_stage0AlphaArg1 = stageValue;
    }
    m_captured = true;
    return true;
}

void D3DContext::StateGuard::Restore() {
    if (!m_captured) {
        return;
    }
    if (m_context.m_stateBlock && FAILED(m_context.m_stateBlock->Apply())) {
        Log::Error("IDirect3DStateBlock9::Apply failed");
    }
    if (m_context.m_device) {
        static constexpr D3DRENDERSTATETYPE kRenderStates[kRenderStateCount] = {
            D3DRS_LIGHTING,          D3DRS_FOGENABLE,       D3DRS_CULLMODE,
            D3DRS_SRGBWRITEENABLE,   D3DRS_ALPHATESTENABLE, D3DRS_ALPHABLENDENABLE,
            D3DRS_SRCBLEND,          D3DRS_DESTBLEND,       D3DRS_BLENDOP,
            D3DRS_ZENABLE,           D3DRS_ZWRITEENABLE,    D3DRS_STENCILENABLE,
            D3DRS_SCISSORTESTENABLE, D3DRS_COLORWRITEENABLE,
        };
        for (int i = 0; i < kRenderStateCount; ++i) {
            m_context.m_device->SetRenderState(kRenderStates[i], m_renderStateValues[i]);
        }
        for (DWORD stage = 0; stage < 16; ++stage) {
            m_context.m_device->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE,
                                                m_samplerSrgb[stage]);
        }
        m_context.m_device->SetTextureStageState(0, D3DTSS_COLOROP, m_stage0ColorOp);
        m_context.m_device->SetTextureStageState(0, D3DTSS_COLORARG1, m_stage0ColorArg1);
        m_context.m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, m_stage0AlphaOp);
        m_context.m_device->SetTextureStageState(0, D3DTSS_ALPHAARG1, m_stage0AlphaArg1);
        for (DWORD stage = 0; stage < 16; ++stage) {
            m_context.m_device->SetTexture(stage, m_textures[stage]);
            if (m_textures[stage]) {
                m_textures[stage]->Release();
                m_textures[stage] = nullptr;
            }
        }
        m_context.m_device->SetVertexShader(m_vertexShader);
        m_context.m_device->SetPixelShader(m_pixelShader);
    }
    if (m_vertexShader) {
        m_vertexShader->Release();
        m_vertexShader = nullptr;
    }
    if (m_pixelShader) {
        m_pixelShader->Release();
        m_pixelShader = nullptr;
    }
    m_captured = false;
}

} // namespace uipbr
