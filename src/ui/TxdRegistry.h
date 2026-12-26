#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

struct RwRaster;
struct RwTexture;
struct RwTexDictionary;
struct IDirect3DTexture9;

namespace uipbr {

// Maps the RenderWare raster currently bound by the game back to the real
// RwTexture, its TXD dictionary and the names exposed by the runtime. The TXD
// name is captured from CTxdStore slots as they are added/loaded; it is never
// inferred from the texture's visual purpose.
class TxdRegistry {
public:
    struct TextureInfo {
        RwTexture* texture = nullptr;
        IDirect3DTexture9* d3dTexture = nullptr;
        RwTexDictionary* dictionary = nullptr;
        std::string txdName;
        std::string textureName;
    };

    static TxdRegistry& Instance();

    // Installs the CTxdStore inline hooks. Safe to call more than once.
    bool InstallHooks();
    void UninstallHooks();

    // Re-registers all currently loaded dictionaries that already have a known
    // slot name. Useful after a late initialization.
    void RefreshLoadedDictionaries();

    void Clear();

    bool LookupByRaster(RwRaster* raster, TextureInfo& out) const;
    bool SlotName(int index, std::string& out) const;
    unsigned int TextureCount() const;
    unsigned int DictionaryCount() const;
    bool HooksInstalled() const { return m_hooksInstalled; }
    unsigned int HookInstallFailures() const { return m_hookInstallFailures; }

    // Internal callbacks used by the CTxdStore hooks. Public only because the
    // hook functions are free functions in an anonymous namespace.
    void OnSlotName(int index, const char* name);
    void OnDictionaryLoaded(int index);
    void OnDictionaryRemoved(int index);
    void OnSlotRemoved(int index);
    void OnTexture(const TextureInfo& info);

private:
    TxdRegistry() = default;

    void RegisterDictionary(RwTexDictionary* dictionary, const std::string& txdName);
    void UnregisterDictionary(RwTexDictionary* dictionary);

    mutable std::mutex m_mutex;
    std::unordered_map<int, std::string> m_slotNames;
    std::unordered_map<RwTexDictionary*, std::string> m_dictionaryNames;
    std::unordered_map<RwRaster*, TextureInfo> m_rasterMap;
    bool m_hooksInstalled = false;
    unsigned int m_hookInstallFailures = 0;
};

} // namespace uipbr
