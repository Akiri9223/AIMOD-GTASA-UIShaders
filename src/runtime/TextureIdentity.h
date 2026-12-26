#pragma once

#include "config/Config.h"

#include <d3d9.h>
#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

struct RwTexture;
struct RwRaster;

namespace uipbr {

// Runtime identity of a texture object. Pointer + generation is only an
// in-process cache key; material matching uses TXD/name, normalized source path,
// resource hash and content hash instead of a permanent raw pointer.
struct TextureIdentity {
    std::uint64_t generation = 0;
    RwTexture* texture = nullptr;
    RwRaster* raster = nullptr;
    IDirect3DTexture9* d3dTexture = nullptr;

    std::string txdName;
    std::string textureName;
    std::string sourcePath;

    std::uint32_t width = 0;
    std::uint32_t height = 0;
    D3DFORMAT format = D3DFMT_UNKNOWN;

    std::uint64_t resourceHash = 0;
    std::uint64_t contentHash = 0;

    std::uint64_t firstSeenDraw = 0;
    std::uint64_t lastUsedDraw = 0;
    std::uint64_t usageCount = 0;

    // UI/non-UI usage observations. These are diagnostic evidence only; the
    // material and draw-replacement decisions remain rules/state driven.
    std::uint64_t confirmedUiDraws = 0;
    std::uint64_t probableUiDraws = 0;
    std::uint64_t unknownDraws = 0;
    std::uint64_t nonUiDraws = 0;
    std::uint64_t firstUiDraw = 0;
    std::uint64_t lastUiDraw = 0;

    bool contentHashAttempted = false;
    bool contentHashFailed = false;
};

// Tracks RenderWare and D3D9 texture objects independently of TXD dictionaries.
// Content hashing is cached per generation and is attempted at most once; no
// texture is read back on every draw.
class TextureIdentityRegistry {
public:
    static TextureIdentityRegistry& Instance();

    bool InstallHooks();
    void UninstallHooks();
    bool InstallD3DXHooks();
    void UninstallD3DXHooks();
    void Configure(const UiConfig& config);
    void SetGameDirectory(const std::filesystem::path& directory);
    void Clear();
    void OnDeviceLost();

    bool ResolveRaster(RwRaster* raster, TextureIdentity& out);
    bool ResolveTexture(RwTexture* texture, TextureIdentity& out);
    bool ResolveD3DTexture(IDirect3DTexture9* texture, TextureIdentity& out);

    bool ByRwTexture(RwTexture* texture, TextureIdentity& out) const;
    bool ByD3DTexture(IDirect3DTexture9* texture, TextureIdentity& out) const;

    void BeginRwTextureDestroy(RwTexture* texture);
    void EndRwTextureDestroy(RwTexture* texture);
    void RegisterRwTexture(RwTexture* texture);
    void UnregisterRwTexture(RwTexture* texture);
    void SetRwTextureRaster(RwTexture* texture, RwRaster* raster);
    void SetRwTextureName(RwTexture* texture, const std::string& textureName);

    void NoteTxdTexture(RwTexture* texture, const std::string& txdName,
                        const std::string& textureName);
    void OnTextureRead(RwTexture* texture, const std::string& sourcePath);
    void NoteD3DCreateTexture(IDirect3DTexture9* texture, const D3DSURFACE_DESC& desc);
    void NoteD3DTexturePath(IDirect3DTexture9* texture, const std::string& sourcePath);
    void NoteD3DSetTexture(IDirect3DTexture9* texture);
    void LinkD3DTexture(RwTexture* texture, IDirect3DTexture9* d3dTexture);
    void NoteDraw(const TextureIdentity& identity, std::uint64_t drawId);
    // uiClass mirrors UiClass: 0=NonUi, 1=Unknown, 2=Probable, 3=Confirmed.
    void NoteUsage(const TextureIdentity& identity, std::uint64_t drawId, int uiClass);

    bool HooksInstalled() const { return m_hooksInstalled; }
    unsigned int HookFailures() const { return m_hookFailures; }
    std::size_t IdentityCount() const;

private:
    TextureIdentityRegistry() = default;

    struct Record {
        TextureIdentity identity;
    };

    std::shared_ptr<Record> EnsureTexture(RwTexture* texture, RwRaster* raster,
                                          bool allowCreate);
    std::shared_ptr<Record> EnsureRaster(RwRaster* raster, bool allowCreate);
    std::shared_ptr<Record> EnsureD3DTexture(IDirect3DTexture9* texture,
                                             const D3DSURFACE_DESC* desc, bool allowCreate);
    void RemoveTexture(RwTexture* texture);
    void UpdateRasterMapping(const std::shared_ptr<Record>& record, RwRaster* raster);
    void TryContentHash(Record& record);
    std::uint64_t TryFileHash(const std::string& sourcePath) const;

    mutable std::mutex m_mutex;
    std::unordered_map<RwTexture*, std::shared_ptr<Record>> m_byTexture;
    std::unordered_map<RwRaster*, std::shared_ptr<Record>> m_byRaster;
    std::unordered_map<IDirect3DTexture9*, std::shared_ptr<Record>> m_byD3D;
    std::unordered_set<RwTexture*> m_destroyingTextures;

    UiConfig m_config{};
    std::filesystem::path m_gameDirectory;
    std::uint64_t m_nextGeneration = 0;
    bool m_hooksInstalled = false;
    unsigned int m_hookFailures = 0;
    bool m_identityLimitLogged = false;
};

} // namespace uipbr
