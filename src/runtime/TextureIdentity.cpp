#include "runtime/TextureIdentity.h"

#include "common/Log.h"
#include "common/StringUtil.h"
#include "ui/Im2DHook.h"

#include <RenderWare.h>
#include <safetyhook.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>

namespace uipbr {
namespace {

constexpr std::uintptr_t kRwTextureRead = 0x4C7510;
constexpr std::uintptr_t kRwTextureSetRaster = 0x7F35D0;
constexpr std::uintptr_t kRwTextureCreate = 0x7F37C0;
constexpr std::uintptr_t kRwTextureDestroy = 0x7F3820;
constexpr std::uintptr_t kRwTextureSetName = 0x7F38A0;
constexpr std::uintptr_t kRwTextureStreamRead = 0x8046E0;
constexpr std::uintptr_t kRwD3D9DDSTextureRead = 0x820A10;

constexpr std::uint64_t kFnvOffset = 1469598103934665603ull;
constexpr std::uint64_t kFnvPrime = 1099511628211ull;

safetyhook::InlineHook g_textureReadHook;
safetyhook::InlineHook g_textureSetRasterHook;
safetyhook::InlineHook g_textureCreateHook;
safetyhook::InlineHook g_textureDestroyHook;
safetyhook::InlineHook g_textureSetNameHook;
safetyhook::InlineHook g_textureStreamReadHook;
safetyhook::InlineHook g_ddstextureReadHook;
safetyhook::InlineHook g_d3dxCreateTextureFromFileAHook;
safetyhook::InlineHook g_d3dxCreateTextureFromFileWHook;
safetyhook::InlineHook g_d3dxCreateTextureFromFileExAHook;
safetyhook::InlineHook g_d3dxCreateTextureFromFileExWHook;
bool g_d3dxHooksInstalled = false;

using D3DXCreateTextureFromFileAFn = HRESULT(WINAPI*)(IDirect3DDevice9*, LPCSTR,
                                                      IDirect3DTexture9**);
using D3DXCreateTextureFromFileWFn = HRESULT(WINAPI*)(IDirect3DDevice9*, LPCWSTR,
                                                      IDirect3DTexture9**);
using D3DXCreateTextureFromFileExAFn = HRESULT(WINAPI*)(
    IDirect3DDevice9*, LPCSTR, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, DWORD, DWORD,
    D3DCOLOR, void*, void*, IDirect3DTexture9**);
using D3DXCreateTextureFromFileExWFn = HRESULT(WINAPI*)(
    IDirect3DDevice9*, LPCWSTR, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, DWORD, DWORD,
    D3DCOLOR, void*, void*, IDirect3DTexture9**);

TextureIdentityRegistry& Registry() {
    return TextureIdentityRegistry::Instance();
}

std::uint64_t HashBytes(std::uint64_t hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= kFnvPrime;
    }
    return hash;
}

std::uint64_t HashU32(std::uint64_t hash, std::uint32_t value) {
    return HashBytes(hash, &value, sizeof(value));
}

std::string NormalizeSourcePath(std::string_view value) {
    std::string text = TrimAscii(value);
    std::replace(text.begin(), text.end(), '\\', '/');
    return ToLowerAscii(text);
}

bool RasterRowBytes(const RwRaster* raster, int& rowBytes) {
    if (!raster || raster->width <= 0 || raster->height <= 0) {
        return false;
    }
    const int format = RwRasterGetFormat(raster);
    if ((format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMATDEFAULT ||
        (format & (rwRASTERFORMATPAL8 | rwRASTERFORMATPAL4)) != 0) {
        return false;
    }
    int bytesPerPixel = 0;
    switch (format & rwRASTERFORMATPIXELFORMATMASK) {
    case rwRASTERFORMAT1555:
    case rwRASTERFORMAT565:
    case rwRASTERFORMAT4444:
    case rwRASTERFORMAT555:
    case rwRASTERFORMAT16:
        bytesPerPixel = 2;
        break;
    case rwRASTERFORMATLUM8:
        bytesPerPixel = 1;
        break;
    case rwRASTERFORMAT888:
    case rwRASTERFORMAT24:
        bytesPerPixel = 3;
        break;
    case rwRASTERFORMAT8888:
    case rwRASTERFORMAT32:
        bytesPerPixel = 4;
        break;
    default:
        return false;
    }
    const std::uint64_t bytes =
        static_cast<std::uint64_t>(raster->width) * static_cast<std::uint64_t>(bytesPerPixel);
    if (bytes == 0 || bytes > static_cast<std::uint64_t>(RwRasterGetStride(raster))) {
        return false;
    }
    rowBytes = static_cast<int>(bytes);
    return true;
}

bool D3DRowBytes(D3DFORMAT format, UINT width, int& rowBytes) {
    int bytesPerPixel = 0;
    switch (format) {
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_A8B8G8R8:
    case D3DFMT_X8B8G8R8:
    case D3DFMT_A2R10G10B10:
        bytesPerPixel = 4;
        break;
    case D3DFMT_R8G8B8:
        bytesPerPixel = 3;
        break;
    case D3DFMT_A1R5G5B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_R5G6B5:
    case D3DFMT_A8L8:
    case D3DFMT_L16:
    case D3DFMT_R16F:
    case D3DFMT_G16R16F:
        bytesPerPixel = 2;
        break;
    case D3DFMT_A8:
    case D3DFMT_L8:
        bytesPerPixel = 1;
        break;
    case D3DFMT_A16B16G16R16:
    case D3DFMT_A16B16G16R16F:
    case D3DFMT_G32R32F:
        bytesPerPixel = 8;
        break;
    case D3DFMT_R32F:
        bytesPerPixel = 4;
        break;
    default:
        return false;
    }
    const std::uint64_t bytes = static_cast<std::uint64_t>(width) *
                                static_cast<std::uint64_t>(bytesPerPixel);
    if (bytes == 0 || bytes > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    rowBytes = static_cast<int>(bytes);
    return true;
}

struct RasterLockScope {
    RwRaster* raster = nullptr;
    RwUInt8* pixels = nullptr;
    bool locked = false;
    explicit RasterLockScope(RwRaster* value) : raster(value) {}
    ~RasterLockScope() {
        if (locked && raster) {
            RwRasterUnlock(raster);
        }
    }
};

struct D3DLockScope {
    IDirect3DTexture9* texture = nullptr;
    D3DLOCKED_RECT locked{};
    bool isLocked = false;
    explicit D3DLockScope(IDirect3DTexture9* value) : texture(value) {}
    ~D3DLockScope() {
        if (isLocked && texture) {
            texture->UnlockRect(0);
        }
    }
};

HRESULT WINAPI HookD3DXCreateTextureFromFileA(IDirect3DDevice9* device, LPCSTR sourcePath,
                                              IDirect3DTexture9** texture) {
    const HRESULT result =
        g_d3dxCreateTextureFromFileAHook.stdcall<HRESULT>(device, sourcePath, texture);
    if (SUCCEEDED(result) && texture && *texture && sourcePath) {
        Registry().NoteD3DTexturePath(*texture, sourcePath);
    }
    return result;
}

HRESULT WINAPI HookD3DXCreateTextureFromFileW(IDirect3DDevice9* device, LPCWSTR sourcePath,
                                              IDirect3DTexture9** texture) {
    const HRESULT result =
        g_d3dxCreateTextureFromFileWHook.stdcall<HRESULT>(device, sourcePath, texture);
    if (SUCCEEDED(result) && texture && *texture && sourcePath) {
        Registry().NoteD3DTexturePath(*texture, WideToUtf8(sourcePath));
    }
    return result;
}

HRESULT WINAPI HookD3DXCreateTextureFromFileExA(
    IDirect3DDevice9* device, LPCSTR sourcePath, UINT width, UINT height, UINT levels,
    DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter, DWORD mipFilter,
    D3DCOLOR colorKey, void* srcInfo, void* palette, IDirect3DTexture9** texture) {
    const HRESULT result = g_d3dxCreateTextureFromFileExAHook.stdcall<HRESULT>(
        device, sourcePath, width, height, levels, usage, format, pool, filter, mipFilter,
        colorKey, srcInfo, palette, texture);
    if (SUCCEEDED(result) && texture && *texture && sourcePath) {
        Registry().NoteD3DTexturePath(*texture, sourcePath);
    }
    return result;
}

HRESULT WINAPI HookD3DXCreateTextureFromFileExW(
    IDirect3DDevice9* device, LPCWSTR sourcePath, UINT width, UINT height, UINT levels,
    DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter, DWORD mipFilter,
    D3DCOLOR colorKey, void* srcInfo, void* palette, IDirect3DTexture9** texture) {
    const HRESULT result = g_d3dxCreateTextureFromFileExWHook.stdcall<HRESULT>(
        device, sourcePath, width, height, levels, usage, format, pool, filter, mipFilter,
        colorKey, srcInfo, palette, texture);
    if (SUCCEEDED(result) && texture && *texture && sourcePath) {
        Registry().NoteD3DTexturePath(*texture, WideToUtf8(sourcePath));
    }
    return result;
}

RwTexture* __cdecl HookTextureRead(const RwChar* name, const RwChar* maskName) {
    RwTexture* texture = g_textureReadHook.ccall<RwTexture*>(name, maskName);
    if (texture) {
        Registry().RegisterRwTexture(texture);
        if (name) {
            Registry().OnTextureRead(texture, name);
        }
    }
    return texture;
}

RwTexture* __cdecl HookTextureSetRaster(RwTexture* texture, RwRaster* raster) {
    RwTexture* result = g_textureSetRasterHook.ccall<RwTexture*>(texture, raster);
    if (result) {
        Registry().SetRwTextureRaster(result, raster);
    }
    return result;
}

RwTexture* __cdecl HookTextureCreate(RwRaster* raster) {
    RwTexture* texture = g_textureCreateHook.ccall<RwTexture*>(raster);
    if (texture) {
        Registry().RegisterRwTexture(texture);
    }
    return texture;
}

RwBool __cdecl HookTextureDestroy(RwTexture* texture) {
    if (texture) {
        Registry().BeginRwTextureDestroy(texture);
        Registry().UnregisterRwTexture(texture);
    }
    const RwBool result = g_textureDestroyHook.ccall<RwBool>(texture);
    if (texture) {
        Registry().EndRwTextureDestroy(texture);
    }
    return result;
}

RwTexture* __cdecl HookTextureSetName(RwTexture* texture, const RwChar* name) {
    RwTexture* result = g_textureSetNameHook.ccall<RwTexture*>(texture, name);
    if (result) {
        Registry().SetRwTextureName(result, name ? name : "");
    }
    return result;
}

RwTexture* __cdecl HookTextureStreamRead(RwStream* stream) {
    RwTexture* texture = g_textureStreamReadHook.ccall<RwTexture*>(stream);
    if (texture) {
        Registry().RegisterRwTexture(texture);
    }
    return texture;
}

RwTexture* __cdecl HookDDSTextureRead(const RwChar* name, const RwChar* maskName) {
    RwTexture* texture = g_ddstextureReadHook.ccall<RwTexture*>(name, maskName);
    if (texture) {
        Registry().RegisterRwTexture(texture);
        if (name) {
            Registry().OnTextureRead(texture, name);
        }
    }
    return texture;
}

} // namespace

TextureIdentityRegistry& TextureIdentityRegistry::Instance() {
    static TextureIdentityRegistry instance;
    return instance;
}

bool TextureIdentityRegistry::InstallHooks() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_hooksInstalled) {
        return true;
    }

    g_textureReadHook = safetyhook::create_inline(reinterpret_cast<void*>(kRwTextureRead),
                                                  reinterpret_cast<void*>(&HookTextureRead));
    g_textureSetRasterHook = safetyhook::create_inline(
        reinterpret_cast<void*>(kRwTextureSetRaster), reinterpret_cast<void*>(&HookTextureSetRaster));
    g_textureCreateHook = safetyhook::create_inline(
        reinterpret_cast<void*>(kRwTextureCreate), reinterpret_cast<void*>(&HookTextureCreate));
    g_textureDestroyHook = safetyhook::create_inline(
        reinterpret_cast<void*>(kRwTextureDestroy), reinterpret_cast<void*>(&HookTextureDestroy));
    g_textureSetNameHook = safetyhook::create_inline(
        reinterpret_cast<void*>(kRwTextureSetName), reinterpret_cast<void*>(&HookTextureSetName));
    g_textureStreamReadHook = safetyhook::create_inline(
        reinterpret_cast<void*>(kRwTextureStreamRead), reinterpret_cast<void*>(&HookTextureStreamRead));
    g_ddstextureReadHook = safetyhook::create_inline(
        reinterpret_cast<void*>(kRwD3D9DDSTextureRead), reinterpret_cast<void*>(&HookDDSTextureRead));

    m_hooksInstalled = static_cast<bool>(g_textureReadHook) &&
                       static_cast<bool>(g_textureSetRasterHook) &&
                       static_cast<bool>(g_textureCreateHook) &&
                       static_cast<bool>(g_textureDestroyHook) &&
                       static_cast<bool>(g_textureSetNameHook) &&
                       static_cast<bool>(g_textureStreamReadHook) &&
                       static_cast<bool>(g_ddstextureReadHook);
    if (!m_hooksInstalled) {
        ++m_hookFailures;
        g_textureReadHook.reset();
        g_textureSetRasterHook.reset();
        g_textureCreateHook.reset();
        g_textureDestroyHook.reset();
        g_textureSetNameHook.reset();
        g_textureStreamReadHook.reset();
        g_ddstextureReadHook.reset();
    }
    return m_hooksInstalled;
}

void TextureIdentityRegistry::UninstallHooks() {
    UninstallD3DXHooks();
    std::lock_guard<std::mutex> lock(m_mutex);
    g_textureReadHook.reset();
    g_textureSetRasterHook.reset();
    g_textureCreateHook.reset();
    g_textureDestroyHook.reset();
    g_textureSetNameHook.reset();
    g_textureStreamReadHook.reset();
    g_ddstextureReadHook.reset();
    m_hooksInstalled = false;
}

bool TextureIdentityRegistry::InstallD3DXHooks() {
    if (g_d3dxHooksInstalled) {
        return true;
    }
    HMODULE module = nullptr;
    for (int version = 43; version >= 24 && !module; --version) {
        char name[32]{};
        std::snprintf(name, sizeof(name), "d3dx9_%d.dll", version);
        module = GetModuleHandleA(name);
    }
    if (!module) {
        module = GetModuleHandleA("d3dx9.dll");
    }
    if (!module) {
        return false;
    }

    const auto createA = reinterpret_cast<D3DXCreateTextureFromFileAFn>(
        GetProcAddress(module, "D3DXCreateTextureFromFileA"));
    const auto createW = reinterpret_cast<D3DXCreateTextureFromFileWFn>(
        GetProcAddress(module, "D3DXCreateTextureFromFileW"));
    const auto createExA = reinterpret_cast<D3DXCreateTextureFromFileExAFn>(
        GetProcAddress(module, "D3DXCreateTextureFromFileExA"));
    const auto createExW = reinterpret_cast<D3DXCreateTextureFromFileExWFn>(
        GetProcAddress(module, "D3DXCreateTextureFromFileExW"));
    bool installed = false;
    if (createA) {
        g_d3dxCreateTextureFromFileAHook =
            safetyhook::create_inline(reinterpret_cast<void*>(createA),
                                      reinterpret_cast<void*>(&HookD3DXCreateTextureFromFileA));
        installed = static_cast<bool>(g_d3dxCreateTextureFromFileAHook);
    }
    if (createW) {
        g_d3dxCreateTextureFromFileWHook =
            safetyhook::create_inline(reinterpret_cast<void*>(createW),
                                      reinterpret_cast<void*>(&HookD3DXCreateTextureFromFileW));
        installed = installed || static_cast<bool>(g_d3dxCreateTextureFromFileWHook);
    }
    if (createExA) {
        g_d3dxCreateTextureFromFileExAHook =
            safetyhook::create_inline(reinterpret_cast<void*>(createExA),
                                      reinterpret_cast<void*>(&HookD3DXCreateTextureFromFileExA));
        installed = installed || static_cast<bool>(g_d3dxCreateTextureFromFileExAHook);
    }
    if (createExW) {
        g_d3dxCreateTextureFromFileExWHook =
            safetyhook::create_inline(reinterpret_cast<void*>(createExW),
                                      reinterpret_cast<void*>(&HookD3DXCreateTextureFromFileExW));
        installed = installed || static_cast<bool>(g_d3dxCreateTextureFromFileExWHook);
    }
    g_d3dxHooksInstalled = installed;
    if (installed) {
        Log::Info("D3DX external texture hooks installed");
    }
    return installed;
}

void TextureIdentityRegistry::UninstallD3DXHooks() {
    if (g_d3dxCreateTextureFromFileAHook) {
        g_d3dxCreateTextureFromFileAHook.reset();
    }
    if (g_d3dxCreateTextureFromFileWHook) {
        g_d3dxCreateTextureFromFileWHook.reset();
    }
    if (g_d3dxCreateTextureFromFileExAHook) {
        g_d3dxCreateTextureFromFileExAHook.reset();
    }
    if (g_d3dxCreateTextureFromFileExWHook) {
        g_d3dxCreateTextureFromFileExWHook.reset();
    }
    g_d3dxHooksInstalled = false;
}

void TextureIdentityRegistry::Configure(const UiConfig& config) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_config = config;
}

void TextureIdentityRegistry::SetGameDirectory(const std::filesystem::path& directory) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_gameDirectory = directory;
}

void TextureIdentityRegistry::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_byTexture.clear();
    m_byRaster.clear();
    m_byD3D.clear();
    m_destroyingTextures.clear();
    m_identityLimitLogged = false;
}

void TextureIdentityRegistry::OnDeviceLost() {
    Clear();
}

std::size_t TextureIdentityRegistry::IdentityCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_byTexture.size() + m_byD3D.size();
}

void TextureIdentityRegistry::UpdateRasterMapping(const std::shared_ptr<Record>& record,
                                                 RwRaster* raster) {
    if (!record) {
        return;
    }
    if (record->identity.raster && record->identity.raster != raster) {
        auto old = m_byRaster.find(record->identity.raster);
        if (old != m_byRaster.end() && old->second == record) {
            m_byRaster.erase(old);
        }
    }
    record->identity.raster = raster;
    if (raster) {
        m_byRaster[raster] = record;
    }
}

std::shared_ptr<TextureIdentityRegistry::Record>
TextureIdentityRegistry::EnsureTexture(RwTexture* texture, RwRaster* raster, bool allowCreate) {
    if (!texture || m_destroyingTextures.find(texture) != m_destroyingTextures.end()) {
        return nullptr;
    }
    auto existing = m_byTexture.find(texture);
    if (existing != m_byTexture.end()) {
        if (raster && existing->second->identity.raster != raster) {
            UpdateRasterMapping(existing->second, raster);
        }
        return existing->second;
    }
    if (!allowCreate) {
        return nullptr;
    }
    if (m_config.maxIdentities > 0) {
        const std::size_t count = m_byTexture.size() + m_byD3D.size();
        if (count >= static_cast<std::size_t>(m_config.maxIdentities)) {
            if (!m_identityLimitLogged) {
                m_identityLimitLogged = true;
                Log::Warning("texture identity limit reached (%d); new textures are not tracked",
                             m_config.maxIdentities);
            }
            return nullptr;
        }
    }

    auto record = std::make_shared<Record>();
    record->identity.generation = ++m_nextGeneration;
    record->identity.texture = texture;
    record->identity.raster = raster;
    if (raster) {
        record->identity.width = static_cast<std::uint32_t>(std::max(raster->width, 0));
        record->identity.height = static_cast<std::uint32_t>(std::max(raster->height, 0));
    }
    if (texture->name[0] != '\0') {
        record->identity.textureName = texture->name;
    }
    m_byTexture[texture] = record;
    if (raster) {
        m_byRaster[raster] = record;
    }
    return record;
}

std::shared_ptr<TextureIdentityRegistry::Record>
TextureIdentityRegistry::EnsureRaster(RwRaster* raster, bool allowCreate) {
    if (!raster) {
        return nullptr;
    }
    auto existing = m_byRaster.find(raster);
    if (existing != m_byRaster.end()) {
        return existing->second;
    }
    if (!allowCreate) {
        return nullptr;
    }
    auto record = std::make_shared<Record>();
    record->identity.generation = ++m_nextGeneration;
    record->identity.raster = raster;
    record->identity.width = static_cast<std::uint32_t>(std::max(raster->width, 0));
    record->identity.height = static_cast<std::uint32_t>(std::max(raster->height, 0));
    m_byRaster[raster] = record;
    return record;
}

std::shared_ptr<TextureIdentityRegistry::Record>
TextureIdentityRegistry::EnsureD3DTexture(IDirect3DTexture9* texture, const D3DSURFACE_DESC* desc,
                                          bool allowCreate) {
    if (!texture) {
        return nullptr;
    }
    auto existing = m_byD3D.find(texture);
    if (existing != m_byD3D.end()) {
        return existing->second;
    }
    if (!allowCreate) {
        return nullptr;
    }
    // Callers must obtain the surface description outside m_mutex. This keeps
    // D3D9 COM calls out of the global registry lock.
    if (!desc) {
        return nullptr;
    }
    auto record = std::make_shared<Record>();
    record->identity.generation = ++m_nextGeneration;
    record->identity.d3dTexture = texture;
    record->identity.width = desc->Width;
    record->identity.height = desc->Height;
    record->identity.format = desc->Format;
    m_byD3D[texture] = record;
    return record;
}

void TextureIdentityRegistry::BeginRwTextureDestroy(RwTexture* texture) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_destroyingTextures.insert(texture);
}

void TextureIdentityRegistry::EndRwTextureDestroy(RwTexture* texture) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_destroyingTextures.erase(texture);
}

void TextureIdentityRegistry::RegisterRwTexture(RwTexture* texture) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    EnsureTexture(texture, texture->raster, true);
}

void TextureIdentityRegistry::UnregisterRwTexture(RwTexture* texture) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_byTexture.find(texture);
    if (it == m_byTexture.end()) {
        return;
    }
    const auto record = it->second;
    if (record->identity.raster) {
        auto rasterIt = m_byRaster.find(record->identity.raster);
        if (rasterIt != m_byRaster.end() && rasterIt->second == record) {
            m_byRaster.erase(rasterIt);
        }
    }
    if (record->identity.d3dTexture) {
        auto d3dIt = m_byD3D.find(record->identity.d3dTexture);
        if (d3dIt != m_byD3D.end() && d3dIt->second == record) {
            m_byD3D.erase(d3dIt);
        }
    }
    m_byTexture.erase(it);
}

void TextureIdentityRegistry::SetRwTextureRaster(RwTexture* texture, RwRaster* raster) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureTexture(texture, raster, true);
    if (record) {
        UpdateRasterMapping(record, raster);
        if (raster) {
            record->identity.width = static_cast<std::uint32_t>(std::max(raster->width, 0));
            record->identity.height = static_cast<std::uint32_t>(std::max(raster->height, 0));
        }
    }
}

void TextureIdentityRegistry::SetRwTextureName(RwTexture* texture, const std::string& textureName) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureTexture(texture, texture->raster, true);
    if (record) {
        record->identity.textureName = textureName;
    }
}

void TextureIdentityRegistry::NoteTxdTexture(RwTexture* texture, const std::string& txdName,
                                             const std::string& textureName) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureTexture(texture, texture->raster, true);
    if (record) {
        record->identity.txdName = txdName;
        if (!textureName.empty()) {
            record->identity.textureName = textureName;
        }
    }
}

void TextureIdentityRegistry::OnTextureRead(RwTexture* texture, const std::string& sourcePath) {
    if (!texture) {
        return;
    }
    const std::string normalized = NormalizeSourcePath(sourcePath);
    TextureIdentity snapshot;
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto record = EnsureTexture(texture, texture->raster, true);
        if (!record) {
            return;
        }
        record->identity.sourcePath = normalized;
        snapshot = record->identity;
        generation = snapshot.generation;
    }

    if (Im2DHook::KnownUiActive() || Im2DHook::CaptureActive() || !m_config.contentHash) {
        return;
    }
    if (snapshot.resourceHash == 0) {
        snapshot.resourceHash = TryFileHash(snapshot.sourcePath);
    }
    Record local;
    local.identity = snapshot;
    TryContentHash(local);

    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_byTexture.find(texture);
    if (it == m_byTexture.end() || it->second->identity.generation != generation) {
        Log::Debug("texture identity generation changed while hashing file texture");
        return;
    }
    if (it->second->identity.resourceHash == 0) {
        it->second->identity.resourceHash = local.identity.resourceHash;
    }
    it->second->identity.contentHash = local.identity.contentHash;
    it->second->identity.contentHashAttempted = local.identity.contentHashAttempted;
    it->second->identity.contentHashFailed = local.identity.contentHashFailed;
}

void TextureIdentityRegistry::NoteD3DCreateTexture(IDirect3DTexture9* texture,
                                                   const D3DSURFACE_DESC& desc) {
    if (!texture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    // A new CreateTexture result may reuse an old pointer. Replace the old
    // record so pointer reuse always produces a new generation.
    m_byD3D.erase(texture);
    EnsureD3DTexture(texture, &desc, true);
}

void TextureIdentityRegistry::NoteD3DTexturePath(IDirect3DTexture9* texture,
                                                 const std::string& sourcePath) {
    if (!texture) {
        return;
    }
    const std::string normalized = NormalizeSourcePath(sourcePath);
    TextureIdentity snapshot;
    std::uint64_t generation = 0;
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->GetLevelDesc(0, &desc))) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto record = EnsureD3DTexture(texture, &desc, true);
        if (!record) {
            return;
        }
        record->identity.sourcePath = normalized;
        snapshot = record->identity;
        generation = snapshot.generation;
        // Keep the COM object alive while its CPU-readable level is hashed
        // outside the registry lock.
        texture->AddRef();
    }

    if (Im2DHook::KnownUiActive() || Im2DHook::CaptureActive() || !m_config.contentHash) {
        texture->Release();
        return;
    }
    if (snapshot.resourceHash == 0) {
        snapshot.resourceHash = TryFileHash(snapshot.sourcePath);
    }
    Record local;
    local.identity = snapshot;
    TryContentHash(local);
    texture->Release();

    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_byD3D.find(texture);
    if (it == m_byD3D.end() || it->second->identity.generation != generation) {
        Log::Debug("texture identity generation changed while hashing D3D texture");
        return;
    }
    if (it->second->identity.resourceHash == 0) {
        it->second->identity.resourceHash = local.identity.resourceHash;
    }
    it->second->identity.contentHash = local.identity.contentHash;
    it->second->identity.contentHashAttempted = local.identity.contentHashAttempted;
    it->second->identity.contentHashFailed = local.identity.contentHashFailed;
}

void TextureIdentityRegistry::NoteD3DSetTexture(IDirect3DTexture9* texture) {
    if (!texture) {
        return;
    }
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->GetLevelDesc(0, &desc))) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    EnsureD3DTexture(texture, &desc, true);
}

void TextureIdentityRegistry::LinkD3DTexture(RwTexture* texture, IDirect3DTexture9* d3dTexture) {
    if (!texture || !d3dTexture) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureTexture(texture, texture->raster, true);
    if (!record) {
        return;
    }
    record->identity.d3dTexture = d3dTexture;
    if (m_byD3D.find(d3dTexture) == m_byD3D.end()) {
        m_byD3D[d3dTexture] = record;
    }
}

std::uint64_t TextureIdentityRegistry::TryFileHash(const std::string& sourcePath) const {
    if (sourcePath.empty()) {
        return 0;
    }
    std::filesystem::path path = Utf8ToPath(sourcePath);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) && !m_gameDirectory.empty()) {
        path = m_gameDirectory / Utf8ToPath(sourcePath);
    }
    if (!std::filesystem::is_regular_file(path, ec)) {
        return 0;
    }
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size == 0 || size > (64ull * 1024ull * 1024ull)) {
        return 0;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        return 0;
    }
    std::uint64_t hash = kFnvOffset;
    std::array<char, 65536> buffer{};
    while (stream.good()) {
        stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = stream.gcount();
        if (count > 0) {
            hash = HashBytes(hash, buffer.data(), static_cast<std::size_t>(count));
        }
    }
    return hash;
}

void TextureIdentityRegistry::TryContentHash(Record& record) {
    if (!m_config.contentHash || record.identity.contentHashAttempted) {
        return;
    }
    record.identity.contentHashAttempted = true;
    if (record.identity.width > static_cast<std::uint32_t>(m_config.maxHashResolution) ||
        record.identity.height > static_cast<std::uint32_t>(m_config.maxHashResolution)) {
        record.identity.contentHashFailed = true;
        return;
    }

    std::uint64_t hash = kFnvOffset;
    hash = HashU32(hash, record.identity.width);
    hash = HashU32(hash, record.identity.height);

    if (record.identity.raster) {
        RwRaster* raster = record.identity.raster;
        const int format = RwRasterGetFormat(raster);
        int rowBytes = 0;
        const int stride = RwRasterGetStride(raster);
        if (format == 0 || stride <= 0 || !RasterRowBytes(raster, rowBytes) ||
            rowBytes > stride ||
            static_cast<std::uint64_t>(stride) * static_cast<std::uint64_t>(raster->height) >
                std::numeric_limits<std::size_t>::max()) {
            Log::Debug("ContentHash skipped: unsupported raster format=%d stride=%d width=%d height=%d",
                       format, stride, raster->width, raster->height);
            record.identity.contentHashFailed = true;
            return;
        }
        RasterLockScope lockScope(raster);
        lockScope.pixels = RwRasterLock(raster, 0, rwRASTERLOCKREAD);
        if (!lockScope.pixels) {
            Log::Debug("ContentHash skipped: RwRasterLock failed");
            record.identity.contentHashFailed = true;
            return;
        }
        lockScope.locked = true;
        hash = HashU32(hash, static_cast<std::uint32_t>(format));
        for (int y = 0; y < raster->height; ++y) {
            hash = HashBytes(hash,
                             lockScope.pixels + static_cast<std::size_t>(y) *
                                                    static_cast<std::size_t>(stride),
                             static_cast<std::size_t>(rowBytes));
        }
        record.identity.contentHash = hash;
        return;
    }

    if (record.identity.d3dTexture) {
        D3DSURFACE_DESC desc{};
        if (FAILED(record.identity.d3dTexture->GetLevelDesc(0, &desc))) {
            record.identity.contentHashFailed = true;
            return;
        }
        int rowBytes = 0;
        if (!D3DRowBytes(desc.Format, desc.Width, rowBytes) ||
            desc.Width == 0 || desc.Height == 0) {
            Log::Debug("ContentHash skipped: unsupported D3D format=%d width=%u height=%u",
                       static_cast<int>(desc.Format), desc.Width, desc.Height);
            record.identity.contentHashFailed = true;
            return;
        }
        D3DLockScope lockScope(record.identity.d3dTexture);
        if (FAILED(record.identity.d3dTexture->LockRect(0, &lockScope.locked, nullptr,
                                                        D3DLOCK_READONLY))) {
            Log::Debug("ContentHash skipped: D3D LockRect failed");
            record.identity.contentHashFailed = true;
            return;
        }
        lockScope.isLocked = true;
        if (!lockScope.locked.pBits || lockScope.locked.Pitch <= 0 ||
            rowBytes > lockScope.locked.Pitch ||
            static_cast<std::uint64_t>(lockScope.locked.Pitch) *
                    static_cast<std::uint64_t>(desc.Height) >
                std::numeric_limits<std::size_t>::max()) {
            Log::Debug("ContentHash skipped: invalid D3D lock pitch");
            record.identity.contentHashFailed = true;
            return;
        }
        hash = HashU32(hash, static_cast<std::uint32_t>(desc.Format));
        for (UINT y = 0; y < desc.Height; ++y) {
            hash = HashBytes(hash,
                             static_cast<const std::uint8_t*>(lockScope.locked.pBits) +
                                 static_cast<std::size_t>(y) *
                                     static_cast<std::size_t>(lockScope.locked.Pitch),
                             static_cast<std::size_t>(rowBytes));
        }
        record.identity.contentHash = hash;
    }
}

bool TextureIdentityRegistry::ResolveRaster(RwRaster* raster, TextureIdentity& out) {
    if (!raster) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureRaster(raster, true);
    if (!record) {
        return false;
    }
    // Content hashing is deliberately not performed from a draw-time resolve.
    // Locking a texture while it is bound/consumed by the renderer can stall or
    // deadlock the render thread. Hash only from load-time hooks instead.
    out = record->identity;
    return true;
}

bool TextureIdentityRegistry::ResolveTexture(RwTexture* texture, TextureIdentity& out) {
    if (!texture) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureTexture(texture, texture->raster, true);
    if (!record) {
        return false;
    }
    out = record->identity;
    return true;
}

bool TextureIdentityRegistry::ResolveD3DTexture(IDirect3DTexture9* texture, TextureIdentity& out) {
    if (!texture) {
        return false;
    }
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->GetLevelDesc(0, &desc))) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto record = EnsureD3DTexture(texture, &desc, true);
    if (!record) {
        return false;
    }
    out = record->identity;
    return true;
}

bool TextureIdentityRegistry::ByRwTexture(RwTexture* texture, TextureIdentity& out) const {
    if (!texture) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_byTexture.find(texture);
    if (it == m_byTexture.end()) {
        return false;
    }
    out = it->second->identity;
    return true;
}

bool TextureIdentityRegistry::ByD3DTexture(IDirect3DTexture9* texture, TextureIdentity& out) const {
    if (!texture) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_byD3D.find(texture);
    if (it == m_byD3D.end()) {
        return false;
    }
    out = it->second->identity;
    return true;
}

void TextureIdentityRegistry::NoteDraw(const TextureIdentity& identity, std::uint64_t drawId) {
    if (identity.texture == nullptr && identity.d3dTexture == nullptr) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    std::shared_ptr<Record> record;
    if (identity.texture) {
        const auto it = m_byTexture.find(identity.texture);
        if (it != m_byTexture.end()) {
            record = it->second;
        }
    }
    if (!record && identity.d3dTexture) {
        const auto it = m_byD3D.find(identity.d3dTexture);
        if (it != m_byD3D.end()) {
            record = it->second;
        }
    }
    if (!record) {
        return;
    }
    if (record->identity.firstSeenDraw == 0) {
        record->identity.firstSeenDraw = drawId;
    }
    record->identity.lastUsedDraw = drawId;
    ++record->identity.usageCount;
}

void TextureIdentityRegistry::NoteUsage(const TextureIdentity& identity, std::uint64_t drawId,
                                        int uiClass) {
    if (identity.texture == nullptr && identity.d3dTexture == nullptr) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    std::shared_ptr<Record> record;
    if (identity.texture) {
        const auto it = m_byTexture.find(identity.texture);
        if (it != m_byTexture.end()) {
            record = it->second;
        }
    }
    if (!record && identity.d3dTexture) {
        const auto it = m_byD3D.find(identity.d3dTexture);
        if (it != m_byD3D.end()) {
            record = it->second;
        }
    }
    if (!record) {
        return;
    }
    switch (uiClass) {
    case 3:
        ++record->identity.confirmedUiDraws;
        break;
    case 2:
        ++record->identity.probableUiDraws;
        break;
    case 1:
        ++record->identity.unknownDraws;
        return;
    default:
        ++record->identity.nonUiDraws;
        return;
    }
    if (record->identity.firstUiDraw == 0) {
        record->identity.firstUiDraw = drawId;
    }
    record->identity.lastUiDraw = drawId;
}

} // namespace uipbr
