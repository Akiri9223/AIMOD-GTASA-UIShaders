#pragma once

#include "config/Config.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace uipbr {

struct TextureIdentity;

struct MaterialDefinition {
    std::string txdName;
    std::string textureName;
    std::filesystem::path directory;

    // Stable internal key for this material folder. It is used by the PBR map
    // cache and identity rules; it is never a runtime texture pointer.
    std::string identityKey;

    // Optional [Identity] aliases. Multiple paths/hashes can point at the same
    // PBR resource folder.
    std::string identityTxdName;
    std::string identityTextureName;
    std::vector<std::string> identityTxdTextures;
    std::vector<std::string> identitySourcePaths;
    std::vector<std::string> identitySourcePathPrefixes;
    std::vector<std::uint64_t> identityResourceHashes;
    std::vector<std::uint64_t> identityContentHashes;
    int identityPriority = 0;
    bool exclude = false;

    std::filesystem::path normalPath;
    std::filesystem::path roughnessPath;
    std::filesystem::path metallicPath;
    std::filesystem::path aoPath;
    std::filesystem::path rimLightMaskPath;
    std::filesystem::path rimSdfPath;
    std::filesystem::path fixedCubemapPath;
    std::filesystem::path refractionNormalPath;
    std::filesystem::path refractionMaskPath;
    std::filesystem::path glassColorPath;
    std::filesystem::path glassMaterialPath;
    std::filesystem::path glassNormalPath;
    std::filesystem::path glassFixedCubemapPath;
    std::filesystem::path glowMapPath;

    bool hasNormal = false;
    bool hasRoughness = false;
    bool hasMetallic = false;
    bool hasAO = false;
    bool glassReflectionEnabled = true;
    bool glassCubemapReflectionEnabled = true;
    bool hasRimLightMask = false;
    bool hasRimSdf = false;
    bool hasFixedCubemap = false;
    bool reflectionEnabled = true;
    bool cubemapReflectionEnabled = true;
    bool hasRefractionNormal = false;
    bool hasDedicatedRefractionNormal = false;
    bool hasSeparateRefractionMask = false;
    bool hasGlassColor = false;
    bool hasGlassMaterial = false;
    bool hasGlassNormal = false;
    bool hasGlassFixedCubemap = false;
    bool glassAvailable = false;
    bool glassEnabled = false;
    bool glassRefractUI = false;
    // Whether the material.ini explicitly set the corresponding switch. This
    // lets Glass Enabled=0 disable the old implicit refraction default while
    // still allowing an explicit [Refraction] Enabled=1 refraction-only setup.
    bool glassExplicit = false;
    bool refractionExplicit = false;
    bool hasGlowMap = false;
    bool glowEnabled = false;
    bool glowTimeEnabled = false;
    bool pbrEnabled = true;
    bool rimEnabled = true;
    bool rimLight = false;
    bool directionalRimLight = false;
    bool sunlightRimlight = false;
    bool bloomEnabled = true;
    bool refractionEnabled = false;
    float specularAAStrength = 0.5f;

    float metallic = 0.0f;
    float roughness = 0.5f;
    float ao = 1.0f;
    float normalStrength = 1.0f;
    float baseColorMultiplier = 1.0f;
    float brightnessMultiplier = 1.0f;
    float metallicMultiplier = 1.0f;
    float roughnessMultiplier = 1.0f;
    float aoMultiplier = 1.0f;
    float glassMetallicMultiplier = 1.0f;
    float glassRoughnessMultiplier = 1.0f;
    float glassAOMultiplier = 1.0f;
    float glassBrightnessMultiplier = 1.0f;
    float glassBaseColorMultiplier = 1.0f;
    float glassSpecularAAStrength = 0.5f;

    // Per-material rim overrides (initialized from the global [RimLight] section).
    float rimIntensity = 1.0f;
    float directionalMinWidth = 1.0f;
    float directionalMaxWidth = 8.0f;
    float directionalWidthCurve = 2.0f;
    float directionalMinIntensity = 0.0f;
    float directionalMaxIntensity = 1.0f;
    float directionalIntensityCurve = 2.0f;
    float directionalMinSaturation = 0.2f;
    float directionalMaxSaturation = 1.0f;
    float directionalSaturationCurve = 2.0f;
    float rimSdfRange = 32.0f;
    float rimExponent = 2.0f;
    float bloomRadius = 4.0f;
    float bloomMinIntensity = 0.0f;
    float bloomMaxIntensity = 1.5f;
    float bloomIntensityCurve = 2.0f;
    float bloomMinSaturation = 0.2f;
    float bloomMaxSaturation = 1.0f;
    float bloomSaturationCurve = 1.0f;
    float glowMultiplier = 1.0f;
    float glowExposure = 1.0f;
    float glowToneMappingExposure = 1.0f;
    // Game-clock hour schedule. Disabled unless at least one time key is set.
    // Defaults describe 19:00 -> 20:00 full, 05:00 -> 06:00 fade out.
    float glowStartTime = 19.0f;
    float glowFullTime = 20.0f;
    float glowFadeStartTime = 5.0f;
    float glowEndTime = 6.0f;
    float refractionStrength = 1.0f;
    float glassNormalStrength = 1.0f;
    float reflectionIntensity = 1.0f;
    float glassReflectionIntensity = 1.0f;
};

// Scans UIShaders/Materials/<TXD>/<texture>/ and builds the only material lookup
// used at draw time. Names come from the actual on-disk folder spelling; lookup
// keys are ASCII-lowercased for Windows-style case-insensitive matching.
class MaterialCatalog {
public:
    struct ScanStats {
        unsigned int txdFolders = 0;
        unsigned int textureFolders = 0;
        unsigned int materials = 0;
        unsigned int skippedFolders = 0;
        unsigned int duplicateKeys = 0;
        unsigned int mapFiles = 0;
        bool limitReached = false;
    };

    struct IdentityMatch {
        const MaterialDefinition* material = nullptr;
        std::string keyType;
        std::string keyValue;
        int priority = 0;
        bool excluded = false;
    };

    void Clear();
    bool Scan(const std::filesystem::path& materialsDirectory, int maxMaterialCount,
              int maxTextureCache, std::vector<std::string>& warnings);

    const MaterialDefinition* Find(std::string_view txdName,
                                   std::string_view textureName) const;
    const MaterialDefinition* FindByIdentity(const TextureIdentity& identity,
                                             IdentityMatch* outMatch = nullptr) const;
    // Fallback material with safe PBR defaults. It is used only by an explicit
    // opt-in path and never shadows a configured TXD/path/hash material.
    const MaterialDefinition& DefaultMaterial() const { return m_defaultMaterial; }
    const std::unordered_map<std::string, MaterialDefinition>& All() const { return m_materials; }
    const ScanStats& Stats() const { return m_stats; }

    static std::string MakeKey(std::string_view txdName, std::string_view textureName);

private:
    struct RuleEntry {
        std::string materialKey;
        int priority = 0;
    };
    struct PrefixRule {
        std::string prefix;
        std::string materialKey;
        int priority = 0;
        bool exclude = false;
    };

    static bool ParseMaterialIni(const std::filesystem::path& path, MaterialDefinition& out,
                                 std::vector<std::string>& warnings);
    void BuildIdentityIndex();
    void AddIdentityRule(const std::string& keyType, const std::string& keyValue,
                         const std::string& materialKey, int priority, bool exclude);

    std::unordered_map<std::string, MaterialDefinition> m_materials;
    MaterialDefinition m_defaultMaterial = [] {
        MaterialDefinition material;
        material.identityKey = "__default__";
        material.pbrEnabled = true;
        material.reflectionEnabled = false;
        material.rimEnabled = false;
        material.bloomEnabled = false;
        material.glassEnabled = false;
        material.roughness = 0.5f;
        material.metallic = 0.0f;
        material.ao = 1.0f;
        return material;
    }();
    std::unordered_map<std::string, std::vector<RuleEntry>> m_identityRules;
    std::vector<PrefixRule> m_prefixRules;
    std::unordered_set<std::string> m_excludedKeys;
    ScanStats m_stats{};
};

} // namespace uipbr
