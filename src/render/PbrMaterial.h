#pragma once

#include "material/MaterialCatalog.h"

#include <d3d9.h>
#include <windows.h>

#include <cstdint>
#include <string>
#include <unordered_map>

namespace uipbr {

class PbrMaterialCache {
public:
    struct Defaults {
        IDirect3DTexture9* flatNormal = nullptr;
        IDirect3DTexture9* white = nullptr;
        IDirect3DTexture9* black = nullptr;
    };

    bool Initialize(IDirect3DDevice9* device, int maxTextures);
    void Shutdown();
    void OnDeviceLost();

    // Loads optional maps on first use. Missing or failed maps are valid and
    // are replaced by shader-side defaults.
    struct Acquired {
        IDirect3DTexture9* normal = nullptr;
        IDirect3DTexture9* roughness = nullptr;
        IDirect3DTexture9* metallic = nullptr;
        IDirect3DTexture9* ao = nullptr;
        IDirect3DTexture9* rimLight = nullptr;
        IDirect3DTexture9* rimSdf = nullptr;
        IDirect3DTexture9* refractionNormal = nullptr;
        IDirect3DTexture9* refractionMask = nullptr;
        IDirect3DTexture9* glassColor = nullptr;
        IDirect3DTexture9* glassMaterial = nullptr;
        IDirect3DTexture9* glassNormal = nullptr;
        IDirect3DTexture9* glowMap = nullptr;
        IDirect3DCubeTexture9* fixedCubemap = nullptr;
        int fixedCubemapMipCount = 1;
        IDirect3DCubeTexture9* glassFixedCubemap = nullptr;
        int glassFixedCubemapMipCount = 1;
        bool hasNormal = false;
        bool hasRoughness = false;
        bool hasMetallic = false;
        bool hasAO = false;
        bool hasRimLightMask = false;
        bool hasRimSdf = false;
        bool hasFixedCubemap = false;
        bool hasGlassFixedCubemap = false;
        bool hasRefractionNormal = false;
        bool hasSeparateRefractionMask = false;
        bool hasGlassColor = false;
        bool hasGlassMaterial = false;
        bool hasGlassNormal = false;
        bool hasGlowMap = false;
    };

    bool Acquire(const MaterialDefinition& definition, Acquired& out);

    const Defaults& GetDefaults() const { return m_defaults; }
    unsigned int LoadedMaterialCount() const { return static_cast<unsigned int>(m_materials.size()); }

private:
    struct Entry {
        IDirect3DTexture9* normal = nullptr;
        IDirect3DTexture9* roughness = nullptr;
        IDirect3DTexture9* metallic = nullptr;
        IDirect3DTexture9* ao = nullptr;
        IDirect3DTexture9* rimLight = nullptr;
        IDirect3DTexture9* rimSdf = nullptr;
        IDirect3DTexture9* refractionNormal = nullptr;
        IDirect3DTexture9* refractionMask = nullptr;
        IDirect3DTexture9* glassColor = nullptr;
        IDirect3DTexture9* glassMaterial = nullptr;
        IDirect3DTexture9* glassNormal = nullptr;
        IDirect3DTexture9* glowMap = nullptr;
        IDirect3DCubeTexture9* fixedCubemap = nullptr;
        int fixedCubemapMipCount = 1;
        IDirect3DCubeTexture9* glassFixedCubemap = nullptr;
        int glassFixedCubemapMipCount = 1;
        bool attempted = false;
        std::uint64_t lastUsed = 0;
    };

    void ReleaseEntry(Entry& entry);
    void TrimToBudget(const std::string& keepKey);

    IDirect3DDevice9* m_device = nullptr;
    Defaults m_defaults{};
    std::unordered_map<std::string, Entry> m_materials;
    std::size_t m_loadedTextureCount = 0;
    std::size_t m_maxTextures = 256;
    std::uint64_t m_accessCounter = 0;
    bool m_initialized = false;
};

} // namespace uipbr
