#include "render/PbrMaterial.h"

#include "common/Log.h"
#include "common/StringUtil.h"
#include "graphics/TextureLoader.h"

#include <algorithm>

namespace uipbr {
namespace {

IDirect3DTexture9* LoadOrNull(IDirect3DDevice9* device, const std::filesystem::path& path,
                              const char* label) {
    if (path.empty()) {
        return nullptr;
    }
    std::string error;
    IDirect3DTexture9* texture = TextureLoader::LoadPng(device, path, error);
    if (!texture) {
        Log::Warning("failed to load %s map %s: %s", label, PathToUtf8(path).c_str(),
                     error.c_str());
    }
    return texture;
}

IDirect3DTexture9* LoadRoughnessOrNull(IDirect3DDevice9* device,
                                      const std::filesystem::path& path) {
    if (path.empty()) {
        return nullptr;
    }
    std::string error;
    IDirect3DTexture9* texture = TextureLoader::LoadPngRoughness(device, path, error);
    if (!texture) {
        Log::Warning("failed to load roughness map %s: %s", PathToUtf8(path).c_str(),
                     error.c_str());
    } else {
        Log::Info("roughness mip chain loaded: %s levels=%u", PathToUtf8(path).c_str(),
                  static_cast<unsigned int>(texture->GetLevelCount()));
    }
    return texture;
}

} // namespace

bool PbrMaterialCache::Initialize(IDirect3DDevice9* device, int maxTextures) {
    Shutdown();
    if (!device) {
        return false;
    }
    m_device = device;
    m_maxTextures = static_cast<std::size_t>(std::max(maxTextures, 1));
    m_defaults.flatNormal = TextureLoader::CreateFlatNormal(device);
    m_defaults.white = TextureLoader::CreateSolid(device, 255, 255, 255, 255);
    m_defaults.black = TextureLoader::CreateSolid(device, 0, 0, 0, 255);
    m_initialized = m_defaults.flatNormal && m_defaults.white && m_defaults.black;
    if (!m_initialized) {
        Log::Error("failed to create default PBR textures");
    }
    return m_initialized;
}

void PbrMaterialCache::Shutdown() {
    for (auto& pair : m_materials) {
        ReleaseEntry(pair.second);
    }
    m_materials.clear();
    if (m_defaults.flatNormal) {
        m_defaults.flatNormal->Release();
        m_defaults.flatNormal = nullptr;
    }
    if (m_defaults.white) {
        m_defaults.white->Release();
        m_defaults.white = nullptr;
    }
    if (m_defaults.black) {
        m_defaults.black->Release();
        m_defaults.black = nullptr;
    }
    m_device = nullptr;
    m_loadedTextureCount = 0;
    m_initialized = false;
}

void PbrMaterialCache::OnDeviceLost() {
    for (auto& pair : m_materials) {
        ReleaseEntry(pair.second);
        pair.second.attempted = false;
    }
    if (m_defaults.flatNormal) {
        m_defaults.flatNormal->Release();
        m_defaults.flatNormal = nullptr;
    }
    if (m_defaults.white) {
        m_defaults.white->Release();
        m_defaults.white = nullptr;
    }
    if (m_defaults.black) {
        m_defaults.black->Release();
        m_defaults.black = nullptr;
    }
    m_device = nullptr;
    m_loadedTextureCount = 0;
    m_initialized = false;
}

bool PbrMaterialCache::Acquire(const MaterialDefinition& definition, Acquired& out) {
    out = {};
    out.normal = m_defaults.flatNormal;
    out.roughness = m_defaults.white;
    out.metallic = m_defaults.white;
    out.ao = m_defaults.white;
    out.rimLight = m_defaults.white;
    out.rimSdf = m_defaults.white;
    out.refractionNormal = m_defaults.flatNormal;
    out.refractionMask = m_defaults.white;
    out.glassColor = m_defaults.white;
    out.glassMaterial = m_defaults.black;
    out.glassNormal = m_defaults.flatNormal;
    out.glowMap = m_defaults.black;

    if (!m_initialized || !m_device) {
        return false;
    }

    const std::string key = !definition.identityKey.empty()
        ? definition.identityKey
        : MaterialCatalog::MakeKey(definition.txdName, definition.textureName);
    auto it = m_materials.find(key);
    if (it == m_materials.end()) {
        Entry entry;
        it = m_materials.emplace(key, entry).first;
    }
    Entry& entry = it->second;
    entry.lastUsed = ++m_accessCounter;
    if (!entry.attempted) {
        entry.attempted = true;
        entry.normal = LoadOrNull(m_device, definition.normalPath, "normal");
        entry.roughness = LoadRoughnessOrNull(m_device, definition.roughnessPath);
        entry.metallic = LoadOrNull(m_device, definition.metallicPath, "metallic");
        entry.ao = LoadOrNull(m_device, definition.aoPath, "ao");
        entry.rimLight = LoadOrNull(m_device, definition.rimLightMaskPath, "rimlight");
        entry.rimSdf = LoadOrNull(m_device, definition.rimSdfPath, "rim sdf");
        entry.refractionNormal =
            LoadOrNull(m_device, definition.refractionNormalPath, "refraction normal");
        entry.refractionMask =
            LoadOrNull(m_device, definition.refractionMaskPath, "refraction mask");
        entry.glassColor = LoadOrNull(m_device, definition.glassColorPath, "glass color");
        entry.glassMaterial =
            LoadRoughnessOrNull(m_device, definition.glassMaterialPath);
        entry.glassNormal = LoadOrNull(m_device, definition.glassNormalPath, "glass normal");
        entry.glowMap = LoadOrNull(m_device, definition.glowMapPath, "glow map");
        if (!definition.fixedCubemapPath.empty()) {
            std::string error;
            entry.fixedCubemap = TextureLoader::LoadCubemapPng(
                m_device, definition.fixedCubemapPath, entry.fixedCubemapMipCount, error);
            if (!entry.fixedCubemap) {
                Log::Warning("failed to load fixed reflection cubemap %s: %s",
                             PathToUtf8(definition.fixedCubemapPath).c_str(), error.c_str());
            }
        }
        if (!definition.glassFixedCubemapPath.empty()) {
            std::string error;
            entry.glassFixedCubemap = TextureLoader::LoadCubemapPng(
                m_device, definition.glassFixedCubemapPath, entry.glassFixedCubemapMipCount,
                error);
            if (!entry.glassFixedCubemap) {
                Log::Warning("failed to load glass fixed reflection cubemap %s: %s",
                             PathToUtf8(definition.glassFixedCubemapPath).c_str(),
                             error.c_str());
            }
        }
        const auto count = static_cast<std::size_t>((entry.normal != nullptr) +
                                                    (entry.roughness != nullptr) +
                                                    (entry.metallic != nullptr) +
                                                    (entry.ao != nullptr) +
                                                    (entry.rimLight != nullptr) +
                                                    (entry.rimSdf != nullptr) +
                                                    (entry.refractionNormal != nullptr) +
                                                    (entry.refractionMask != nullptr) +
                                                    (entry.glassColor != nullptr) +
                                                    (entry.glassMaterial != nullptr) +
                                                    (entry.glassNormal != nullptr) +
                                                    (entry.glowMap != nullptr) +
                                                    (entry.fixedCubemap != nullptr) +
                                                    (entry.glassFixedCubemap != nullptr));
        m_loadedTextureCount += count;
        TrimToBudget(key);
    }

    if (entry.normal) {
        out.normal = entry.normal;
        out.hasNormal = true;
    }
    if (entry.roughness) {
        out.roughness = entry.roughness;
        out.hasRoughness = true;
    }
    if (entry.metallic) {
        out.metallic = entry.metallic;
        out.hasMetallic = true;
    }
    if (entry.ao) {
        out.ao = entry.ao;
        out.hasAO = true;
    }
    if (entry.rimLight) {
        out.rimLight = entry.rimLight;
        out.hasRimLightMask = true;
    }
    if (entry.rimSdf) {
        out.rimSdf = entry.rimSdf;
        out.hasRimSdf = true;
    }
    if (entry.refractionNormal) {
        out.refractionNormal = entry.refractionNormal;
        out.hasRefractionNormal = true;
    }
    if (entry.refractionMask) {
        out.refractionMask = entry.refractionMask;
        out.hasSeparateRefractionMask = true;
    }
    if (entry.glassColor) {
        out.glassColor = entry.glassColor;
        out.hasGlassColor = true;
    }
    if (entry.glassMaterial) {
        out.glassMaterial = entry.glassMaterial;
        out.hasGlassMaterial = true;
    }
    if (entry.glassNormal) {
        out.glassNormal = entry.glassNormal;
        out.hasGlassNormal = true;
    }
    if (entry.glowMap) {
        out.glowMap = entry.glowMap;
        out.hasGlowMap = true;
    }
    if (entry.fixedCubemap) {
        out.fixedCubemap = entry.fixedCubemap;
        out.hasFixedCubemap = true;
        out.fixedCubemapMipCount = std::max(entry.fixedCubemapMipCount, 1);
    }
    if (entry.glassFixedCubemap) {
        out.glassFixedCubemap = entry.glassFixedCubemap;
        out.hasGlassFixedCubemap = true;
        out.glassFixedCubemapMipCount = std::max(entry.glassFixedCubemapMipCount, 1);
    }
    return true;
}

void PbrMaterialCache::ReleaseEntry(Entry& entry) {
    const auto release = [this](IDirect3DTexture9*& texture) {
        if (texture) {
            texture->Release();
            texture = nullptr;
            if (m_loadedTextureCount > 0) {
                --m_loadedTextureCount;
            }
        }
    };
    release(entry.normal);
    release(entry.roughness);
    release(entry.metallic);
    release(entry.ao);
    release(entry.rimLight);
    release(entry.rimSdf);
    release(entry.refractionNormal);
    release(entry.refractionMask);
    release(entry.glassColor);
    release(entry.glassMaterial);
    release(entry.glassNormal);
    release(entry.glowMap);
    if (entry.fixedCubemap) {
        entry.fixedCubemap->Release();
        entry.fixedCubemap = nullptr;
        if (m_loadedTextureCount > 0) {
            --m_loadedTextureCount;
        }
    }
    entry.fixedCubemapMipCount = 1;
    if (entry.glassFixedCubemap) {
        entry.glassFixedCubemap->Release();
        entry.glassFixedCubemap = nullptr;
        if (m_loadedTextureCount > 0) {
            --m_loadedTextureCount;
        }
    }
    entry.glassFixedCubemapMipCount = 1;
}

void PbrMaterialCache::TrimToBudget(const std::string& keepKey) {
    while (m_loadedTextureCount > m_maxTextures) {
        Entry* oldest = nullptr;
        std::string oldestKey;
        for (auto& pair : m_materials) {
            if (pair.first == keepKey) {
                continue;
            }
            Entry& candidate = pair.second;
            if (!candidate.attempted) {
                continue;
            }
            if (!candidate.normal && !candidate.roughness && !candidate.metallic &&
                !candidate.ao && !candidate.rimLight &&
                !candidate.rimSdf && !candidate.refractionNormal && !candidate.refractionMask &&
                !candidate.glassColor && !candidate.glassMaterial && !candidate.glassNormal &&
                !candidate.fixedCubemap && !candidate.glassFixedCubemap) {
                continue;
            }
            if (!oldest || candidate.lastUsed < oldest->lastUsed) {
                oldest = &candidate;
                oldestKey = pair.first;
            }
        }
        if (!oldest) {
            break;
        }
        ReleaseEntry(*oldest);
        oldest->attempted = false;
        (void)oldestKey;
    }
}

} // namespace uipbr
