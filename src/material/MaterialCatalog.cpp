#include "material/MaterialCatalog.h"

#include "common/StringUtil.h"
#include "config/IniFile.h"
#include "runtime/TextureIdentity.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <system_error>

namespace uipbr {
namespace {

std::vector<std::filesystem::path> SortedChildren(const std::filesystem::path& directory,
                                                  std::error_code& ec) {
    std::vector<std::filesystem::path> result;
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end;
         it.increment(ec)) {
        result.push_back(it->path());
    }
    if (ec) {
        return result;
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return ToLowerAscii(PathToUtf8(a.filename())) < ToLowerAscii(PathToUtf8(b.filename()));
    });
    return result;
}

std::string NormalizeIdentityPath(std::string_view value) {
    std::string text = TrimAscii(value);
    std::replace(text.begin(), text.end(), '\\', '/');
    while (text.rfind("./", 0) == 0) {
        text.erase(0, 2);
    }
    return ToLowerAscii(text);
}

std::vector<std::string> SplitIdentityList(std::string_view value) {
    std::vector<std::string> result;
    std::size_t start = 0;
    while (start <= value.size()) {
        std::size_t end = value.find_first_of(";|", start);
        if (end == std::string_view::npos) {
            end = value.size();
        }
        std::string item = TrimAscii(value.substr(start, end - start));
        if (!item.empty()) {
            result.push_back(std::move(item));
        }
        if (end == value.size()) {
            break;
        }
        start = end + 1;
    }
    return result;
}

bool ParseIdentityHash(std::string_view value, std::uint64_t& out) {
    std::string text = TrimAscii(value);
    if (text.empty()) {
        return false;
    }
    if (text.rfind("0x", 0) == 0 || text.rfind("0X", 0) == 0) {
        text.erase(0, 2);
    }
    if (text.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 16);
    if (errno != 0 || end == text.c_str() || *end != '\0') {
        return false;
    }
    out = static_cast<std::uint64_t>(parsed);
    return true;
}

std::string HexHash(std::uint64_t value) {
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%016llX",
                  static_cast<unsigned long long>(value));
    return buffer;
}

std::string IdentityRuleKey(std::string_view type, std::string_view value) {
    std::string key;
    key.reserve(type.size() + 1 + value.size());
    key.append(type);
    key.push_back(':');
    key.append(value);
    return key;
}

bool IsRegularFile(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && !ec;
}

std::filesystem::path ExistingFile(const std::filesystem::path& directory,
                                   const wchar_t* fileName) {
    const auto exact = directory / fileName;
    if (IsRegularFile(exact)) {
        return exact;
    }

    // Windows is case-insensitive, but the folder may have been copied from a
    // case-sensitive file system. Find the actual spelling case-insensitively.
    std::error_code ec;
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end;
         it.increment(ec)) {
        if (!it->is_regular_file(ec) || ec) {
            continue;
        }
        if (IEqualsAscii(PathToUtf8(it->path().filename()), WideToUtf8(fileName))) {
            return it->path();
        }
    }
    return {};
}

} // namespace

void MaterialCatalog::Clear() {
    m_materials.clear();
    m_identityRules.clear();
    m_prefixRules.clear();
    m_excludedKeys.clear();
    m_stats = {};
}

bool MaterialCatalog::Scan(const std::filesystem::path& materialsDirectory,
                           int maxMaterialCount, int maxTextureCache,
                           std::vector<std::string>& warnings) {
    Clear();

    std::error_code ec;
    if (!std::filesystem::is_directory(materialsDirectory, ec) || ec) {
        warnings.push_back("Materials directory not found: " +
                           PathToUtf8(materialsDirectory));
        return false;
    }

    const auto txdDirectories = SortedChildren(materialsDirectory, ec);
    if (ec) {
        warnings.push_back("failed to enumerate Materials directory: " + ec.message());
        return false;
    }

    unsigned int mapFileCount = 0;
    bool textureCacheWarningEmitted = false;
    for (const auto& txdDirectory : txdDirectories) {
        if (!std::filesystem::is_directory(txdDirectory, ec) || ec) {
            continue;
        }
        ++m_stats.txdFolders;
        const std::string txdName = PathToUtf8(txdDirectory.filename());
        const std::string normalizedTxd = NormalizeResourceName(txdName);
        if (normalizedTxd.empty()) {
            continue;
        }

        std::error_code textureEc;
        const auto textureDirectories = SortedChildren(txdDirectory, textureEc);
        if (textureEc) {
            warnings.push_back("failed to enumerate " + PathToUtf8(txdDirectory) + ": " +
                               textureEc.message());
            continue;
        }

        for (const auto& textureDirectory : textureDirectories) {
            if (!std::filesystem::is_directory(textureDirectory, ec) || ec) {
                continue;
            }
            ++m_stats.textureFolders;
            if (static_cast<int>(m_stats.materials) >= maxMaterialCount) {
                m_stats.limitReached = true;
                warnings.push_back("MaxMaterialCount reached; remaining folders skipped");
                BuildIdentityIndex();
                return true;
            }

            const std::string textureName = PathToUtf8(textureDirectory.filename());
            const std::string normalizedTexture = NormalizeResourceName(textureName);
            if (normalizedTexture.empty()) {
                continue;
            }

            MaterialDefinition definition;
            definition.txdName = txdName;
            definition.textureName = textureName;
            definition.directory = textureDirectory;
            const auto normal = ExistingFile(textureDirectory, L"normal.png");
            const auto roughness = ExistingFile(textureDirectory, L"roughness.png");
            const auto metallic = ExistingFile(textureDirectory, L"metallic.png");
            const auto ao = ExistingFile(textureDirectory, L"ao.png");
            auto rimLightMask = ExistingFile(textureDirectory, L"rimlight.png");
            if (rimLightMask.empty()) {
                rimLightMask = ExistingFile(textureDirectory, L"rim.png");
            }
            auto rimSdf = ExistingFile(textureDirectory, L"rim_sdf.png");
            if (rimSdf.empty()) {
                rimSdf = ExistingFile(textureDirectory, L"rimsdf.png");
            }
            const auto fixedCubemap = ExistingFile(textureDirectory, L"cubemap.png");
            auto refractionNormal = ExistingFile(textureDirectory, L"glassrefraction.png");
            if (refractionNormal.empty()) {
                refractionNormal = ExistingFile(textureDirectory, L"refraction_normal.png");
                if (!refractionNormal.empty()) {
                    warnings.push_back(PathToUtf8(textureDirectory) +
                                       ": refraction_normal.png is deprecated; rename to "
                                       "glassrefraction.png");
                }
            }
            const bool dedicatedRefractionNormal = !refractionNormal.empty();
            if (refractionNormal.empty()) {
                refractionNormal = normal;
            }
            const auto refractionMask = ExistingFile(textureDirectory, L"refraction_mask.png");
            const auto glassColor = ExistingFile(textureDirectory, L"glass.png");
            const auto glassMaterial = ExistingFile(textureDirectory, L"glassmaterial.png");
            const auto glassNormal = ExistingFile(textureDirectory, L"glassnormal.png");
            const auto glassFixedCubemap =
                ExistingFile(textureDirectory, L"glasscubemap.png");
            const auto glowMap = ExistingFile(textureDirectory, L"glowmap.png");
            const auto materialIni = ExistingFile(textureDirectory, L"material.ini");

            definition.normalPath = normal;
            definition.roughnessPath = roughness;
            definition.metallicPath = metallic;
            definition.aoPath = ao;
            definition.rimLightMaskPath = rimLightMask;
            definition.rimSdfPath = rimSdf;
            definition.fixedCubemapPath = fixedCubemap;
            definition.refractionNormalPath = refractionNormal;
            definition.refractionMaskPath = refractionMask;
            definition.glassColorPath = glassColor;
            definition.glassMaterialPath = glassMaterial;
            definition.glassNormalPath = glassNormal;
            definition.glassFixedCubemapPath = glassFixedCubemap;
            definition.glowMapPath = glowMap;
            definition.hasNormal = !normal.empty();
            definition.hasRoughness = !roughness.empty();
            definition.hasMetallic = !metallic.empty();
            definition.hasAO = !ao.empty();
            definition.hasRimLightMask = !rimLightMask.empty();
            definition.hasRimSdf = !rimSdf.empty();
            definition.hasFixedCubemap = !fixedCubemap.empty();
            definition.hasRefractionNormal = !refractionNormal.empty();
            definition.hasDedicatedRefractionNormal = dedicatedRefractionNormal;
            definition.hasSeparateRefractionMask = !refractionMask.empty();
            definition.refractionEnabled = dedicatedRefractionNormal;
            definition.hasGlassColor = !glassColor.empty();
            definition.hasGlassMaterial = !glassMaterial.empty();
            definition.hasGlassNormal = !glassNormal.empty();
            definition.hasGlassFixedCubemap = !glassFixedCubemap.empty();
            definition.hasGlowMap = !glowMap.empty();
            definition.glassAvailable =
                definition.hasGlassColor && definition.hasGlassMaterial &&
                definition.hasGlassNormal;
            definition.glassEnabled = definition.glassAvailable;
            if (!definition.glassAvailable &&
                (definition.hasGlassColor || definition.hasGlassMaterial ||
                 definition.hasGlassNormal)) {
                warnings.push_back("incomplete glass textures in " +
                                   PathToUtf8(textureDirectory) +
                                   "; glass.png, glassmaterial.png and glassnormal.png are all required");
            }

            if (!materialIni.empty()) {
                ParseMaterialIni(materialIni, definition, warnings);
            }
            if (definition.glassEnabled && !definition.glassAvailable) {
                warnings.push_back(PathToUtf8(textureDirectory) +
                                   ": [Glass] Enabled requested but the three glass textures are "
                                   "not all present; glass disabled");
                definition.glassEnabled = false;
            }
            if (!definition.refractionExplicit) {
                // Refraction used to be enabled automatically by the mere
                // presence of refraction_normal.png, even with [Glass]
                // Enabled=0. That made Glass=0 appear to still refract.
                // Default refraction now follows the explicit Glass master
                // switch; an explicit [Refraction] Enabled=1 can still request
                // refraction-only behavior.
                definition.refractionEnabled =
                    definition.hasDedicatedRefractionNormal &&
                    (!definition.glassExplicit || definition.glassEnabled);
            }
            if (definition.glowEnabled && !definition.hasGlowMap) {
                warnings.push_back(PathToUtf8(textureDirectory) +
                                   ": [Glow] Enabled requested but glowmap.png is missing; "
                                   "glow disabled");
                definition.glowEnabled = false;
            }

            const unsigned int fileCount = static_cast<unsigned int>(definition.hasNormal) +
                                           static_cast<unsigned int>(definition.hasRoughness) +
                                           static_cast<unsigned int>(definition.hasMetallic) +
                                           static_cast<unsigned int>(definition.hasAO) +
                                           static_cast<unsigned int>(definition.hasRimLightMask) +
                                           static_cast<unsigned int>(definition.hasRimSdf) +
                                           static_cast<unsigned int>(definition.hasFixedCubemap) +
                                           static_cast<unsigned int>(definition.hasDedicatedRefractionNormal) +
                                           static_cast<unsigned int>(definition.hasSeparateRefractionMask) +
                                           static_cast<unsigned int>(definition.hasGlassColor) +
                                           static_cast<unsigned int>(definition.hasGlassMaterial) +
                                           static_cast<unsigned int>(definition.hasGlassNormal) +
                                           static_cast<unsigned int>(definition.hasGlassFixedCubemap) +
                                           static_cast<unsigned int>(definition.hasGlowMap);
            if (fileCount == 0 && materialIni.empty()) {
                ++m_stats.skippedFolders;
                warnings.push_back("empty material folder skipped: " +
                                   PathToUtf8(textureDirectory));
                continue;
            }
            mapFileCount += fileCount;
            m_stats.mapFiles = mapFileCount;

            if (maxTextureCache > 0 && static_cast<int>(mapFileCount) > maxTextureCache &&
                !textureCacheWarningEmitted) {
                textureCacheWarningEmitted = true;
                warnings.push_back("material map count exceeds MaxTextureCache; the runtime "
                                   "cache evicts least-recently-used material maps");
            }

            const std::string key = MakeKey(txdName, textureName);
            definition.identityKey = key;
            if (m_materials.find(key) != m_materials.end()) {
                ++m_stats.duplicateKeys;
                warnings.push_back("duplicate case-insensitive material key ignored: " + txdName +
                                   "/" + textureName);
                continue;
            }
            m_materials.emplace(key, std::move(definition));
            ++m_stats.materials;
        }
    }

    BuildIdentityIndex();
    return true;
}

const MaterialDefinition* MaterialCatalog::Find(std::string_view txdName,
                                                std::string_view textureName) const {
    TextureIdentity identity;
    identity.txdName = std::string(txdName);
    identity.textureName = std::string(textureName);
    return FindByIdentity(identity);
}

void MaterialCatalog::AddIdentityRule(const std::string& keyType, const std::string& keyValue,
                                      const std::string& materialKey, int priority, bool exclude) {
    if (keyValue.empty()) {
        return;
    }
    const std::string key = IdentityRuleKey(keyType, keyValue);
    if (exclude) {
        m_excludedKeys.insert(key);
        return;
    }
    m_identityRules[key].push_back(RuleEntry{materialKey, priority});
}

void MaterialCatalog::BuildIdentityIndex() {
    m_identityRules.clear();
    m_excludedKeys.clear();
    for (const auto& pair : m_materials) {
        const MaterialDefinition& definition = pair.second;
        const bool exclude = definition.exclude;
        const int txdPriority = 1000 + definition.identityPriority;
        const int resourceHashPriority = 900 + definition.identityPriority;
        const int sourcePathPriority = 800 + definition.identityPriority;
        const int contentHashPriority = 700 + definition.identityPriority;

        if (!definition.txdName.empty() && !definition.textureName.empty()) {
            AddIdentityRule("txd", MakeKey(definition.txdName, definition.textureName),
                            pair.first, txdPriority, exclude);
        }
        if (!definition.identityTxdName.empty() && !definition.identityTextureName.empty()) {
            AddIdentityRule("txd",
                            MakeKey(definition.identityTxdName, definition.identityTextureName),
                            pair.first, txdPriority, exclude);
        }
        for (const auto& key : definition.identityTxdTextures) {
            const auto slash = key.find('/');
            if (slash == std::string::npos) {
                continue;
            }
            AddIdentityRule("txd", MakeKey(key.substr(0, slash), key.substr(slash + 1)),
                            pair.first, txdPriority, exclude);
        }
        for (const auto& path : definition.identitySourcePaths) {
            AddIdentityRule("path", NormalizeIdentityPath(path), pair.first, sourcePathPriority,
                            exclude);
        }
        for (const auto& prefix : definition.identitySourcePathPrefixes) {
            if (prefix.empty()) {
                continue;
            }
            PrefixRule rule;
            rule.prefix = prefix;
            rule.materialKey = pair.first;
            rule.priority = 600 + definition.identityPriority;
            rule.exclude = exclude;
            m_prefixRules.push_back(std::move(rule));
        }
        for (const auto hash : definition.identityResourceHashes) {
            AddIdentityRule("rhash", HexHash(hash), pair.first, resourceHashPriority, exclude);
        }
        for (const auto hash : definition.identityContentHashes) {
            AddIdentityRule("chash", HexHash(hash), pair.first, contentHashPriority, exclude);
        }
    }
}

const MaterialDefinition* MaterialCatalog::FindByIdentity(const TextureIdentity& identity,
                                                         IdentityMatch* outMatch) const {
    if (outMatch) {
        *outMatch = {};
        outMatch->keyType = "none";
    }

    std::vector<std::pair<std::string, std::string>> candidates;
    candidates.reserve(4);
    if (!identity.txdName.empty() && !identity.textureName.empty()) {
        candidates.emplace_back("txd", MakeKey(identity.txdName, identity.textureName));
    }
    if (!identity.sourcePath.empty()) {
        candidates.emplace_back("path", NormalizeIdentityPath(identity.sourcePath));
    }
    if (identity.resourceHash != 0) {
        candidates.emplace_back("rhash", HexHash(identity.resourceHash));
    }
    if (identity.contentHash != 0) {
        candidates.emplace_back("chash", HexHash(identity.contentHash));
    }

    for (const auto& candidate : candidates) {
        const std::string key = IdentityRuleKey(candidate.first, candidate.second);
        if (m_excludedKeys.find(key) != m_excludedKeys.end()) {
            if (outMatch) {
                outMatch->keyType = candidate.first;
                outMatch->keyValue = candidate.second;
                outMatch->excluded = true;
            }
            return nullptr;
        }
    }

    int bestPriority = -1;
    const MaterialDefinition* bestMaterial = nullptr;
    std::string bestType;
    std::string bestValue;
    for (const auto& candidate : candidates) {
        const std::string key = IdentityRuleKey(candidate.first, candidate.second);
        const auto rules = m_identityRules.find(key);
        if (rules == m_identityRules.end()) {
            continue;
        }
        for (const auto& rule : rules->second) {
            const auto material = m_materials.find(rule.materialKey);
            if (material == m_materials.end()) {
                continue;
            }
            if (rule.priority > bestPriority) {
                bestPriority = rule.priority;
                bestMaterial = &material->second;
                bestType = candidate.first;
                bestValue = candidate.second;
            }
        }
    }

    if (!identity.sourcePath.empty()) {
        const std::string normalizedPath = NormalizeIdentityPath(identity.sourcePath);
        for (const auto& rule : m_prefixRules) {
            if (normalizedPath.rfind(rule.prefix, 0) != 0) {
                continue;
            }
            if (rule.exclude) {
                if (outMatch) {
                    outMatch->keyType = "prefix";
                    outMatch->keyValue = rule.prefix;
                    outMatch->excluded = true;
                }
                return nullptr;
            }
            const auto material = m_materials.find(rule.materialKey);
            if (material == m_materials.end()) {
                continue;
            }
            if (rule.priority > bestPriority) {
                bestPriority = rule.priority;
                bestMaterial = &material->second;
                bestType = "prefix";
                bestValue = rule.prefix;
            }
        }
    }

    if (!bestMaterial) {
        return nullptr;
    }
    if (outMatch) {
        outMatch->material = bestMaterial;
        outMatch->keyType = bestType;
        outMatch->keyValue = bestValue;
        outMatch->priority = bestPriority;
    }
    return bestMaterial;
}

std::string MaterialCatalog::MakeKey(std::string_view txdName, std::string_view textureName) {
    return JoinKey(NormalizeResourceName(txdName), NormalizeResourceName(textureName));
}

bool MaterialCatalog::ParseMaterialIni(const std::filesystem::path& path,
                                       MaterialDefinition& out,
                                       std::vector<std::string>& warnings) {
    IniFile ini;
    if (!ini.Load(path)) {
        warnings.push_back("failed to read " + PathToUtf8(path));
        return false;
    }
    for (const auto& warning : ini.Warnings()) {
        warnings.push_back(PathToUtf8(path.filename()) + ": " + warning);
    }

    // New material files separate the base surface and the glass surface into
    // independent sections. Keep the old [Material]/[Glass] names as aliases
    // so existing material folders keep loading.
    const std::string baseSection =
        ini.HasSection("BasePBRMaterial") ? "BasePBRMaterial" : "Material";
    const std::string glassSection =
        ini.HasSection("GlassPBRMaterial") ? "GlassPBRMaterial" : "Glass";
    if (ini.HasSection("BasePBRMaterial") && ini.HasSection("Material")) {
        warnings.push_back(PathToUtf8(path) +
                           ": [Material] is ignored because [BasePBRMaterial] is present");
    }
    if (ini.HasSection("GlassPBRMaterial") && ini.HasSection("Glass")) {
        warnings.push_back(PathToUtf8(path) +
                           ": [Glass] is ignored because [GlassPBRMaterial] is present");
    }

    bool clamped = false;
    bool pbrInvalid = false;
    if (ini.HasKey(baseSection, "EnableBasePBR")) {
        out.pbrEnabled = ini.GetBool(baseSection, "EnableBasePBR", out.pbrEnabled, &pbrInvalid);
    } else if (ini.HasKey(baseSection, "EnablePBR")) {
        out.pbrEnabled = ini.GetBool(baseSection, "EnablePBR", out.pbrEnabled, &pbrInvalid);
    } else if (ini.HasKey(baseSection, "PBR")) {
        out.pbrEnabled = ini.GetBool(baseSection, "PBR", out.pbrEnabled, &pbrInvalid);
    } else if (ini.HasKey(baseSection, "PBREnabled")) {
        out.pbrEnabled = ini.GetBool(baseSection, "PBREnabled", out.pbrEnabled, &pbrInvalid);
    }
    if (pbrInvalid) {
        warnings.push_back(PathToUtf8(path) + ": EnableBasePBR is not a boolean");
    }

    if (ini.HasKey(baseSection, "Metallic") ||
        ini.HasKey(baseSection, "Roughness") ||
        ini.HasKey(baseSection, "AO") ||
        ini.HasKey(baseSection, "Brightness")) {
        warnings.push_back(PathToUtf8(path) +
                           ": Metallic/Roughness/AO/Brightness are deprecated; use "
                           "MetallicMultiplier/RoughnessMultiplier/AOMultiplier/BrightnessMultiplier");
    }
    if (ini.HasKey(baseSection, "EmissiveIntensity")) {
        warnings.push_back(PathToUtf8(path) +
                           ": EmissiveIntensity was removed; use glowmap.png for emission");
    }
    if (ini.HasKey(baseSection, "RoughnessPointFilter")) {
        warnings.push_back(PathToUtf8(path) +
                           ": [BasePBRMaterial] RoughnessPointFilter is deprecated and ignored; "
                           "roughness remains continuous and uses mipmaps/Specular AA");
    }
    out.specularAAStrength =
        ini.GetFloat(baseSection, "SpecularAAStrength", out.specularAAStrength, 0.0f, 8.0f,
                     &clamped);
    if (clamped) {
        warnings.push_back(PathToUtf8(path) +
                           ": [BasePBRMaterial] SpecularAAStrength clamped to 0..8");
    }
    if (ini.HasKey(baseSection, "NormalStrengthMultiplier")) {
        out.normalStrength = ini.GetFloat(baseSection, "NormalStrengthMultiplier",
                                           out.normalStrength, 0.0f, 8.0f, &clamped);
    } else if (ini.HasKey(baseSection, "NormalStrength")) {
        out.normalStrength =
            ini.GetFloat(baseSection, "NormalStrength", out.normalStrength, 0.0f, 8.0f,
                         &clamped);
    }
    if (clamped) {
        warnings.push_back(PathToUtf8(path) + ": NormalStrengthMultiplier clamped to 0..8");
    }
    out.baseColorMultiplier =
        ini.GetFloat(baseSection, "BaseColorMultiplier", out.baseColorMultiplier, 0.0f, 8.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": BaseColorMultiplier clamped to 0..8");

    out.brightnessMultiplier =
        ini.GetFloat(baseSection, "BrightnessMultiplier", out.brightnessMultiplier, 0.0f,
                     std::numeric_limits<float>::max(), &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": BrightnessMultiplier clamped to >= 0");

    out.roughnessMultiplier =
        ini.GetFloat(baseSection, "RoughnessMultiplier", out.roughnessMultiplier, 0.0f, 8.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RoughnessMultiplier clamped to 0..8");

    out.metallicMultiplier =
        ini.GetFloat(baseSection, "MetallicMultiplier", out.metallicMultiplier, 0.0f, 8.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": MetallicMultiplier clamped to 0..8");
    out.aoMultiplier =
        ini.GetFloat(baseSection, "AOMultiplier", out.aoMultiplier, 0.0f, 8.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": AOMultiplier clamped to 0..8");

    bool reflectionInvalid = false;
    out.reflectionEnabled =
        ini.GetBool(baseSection, "ReflectionEnabled", out.reflectionEnabled, &reflectionInvalid);
    if (reflectionInvalid) {
        warnings.push_back(PathToUtf8(path) + ": [Material] ReflectionEnabled is not a boolean");
    }
    if (ini.HasKey(baseSection, "EnableEnvironmentReflection")) {
        out.reflectionEnabled = ini.GetBool(baseSection, "EnableEnvironmentReflection",
                                            out.reflectionEnabled, &reflectionInvalid);
    } else if (ini.HasKey(baseSection, "EnvironmentReflection")) {
        out.reflectionEnabled = ini.GetBool(baseSection, "EnvironmentReflection",
                                            out.reflectionEnabled, &reflectionInvalid);
    } else {
        out.reflectionEnabled =
            ini.GetBool("Reflection", "Enabled", out.reflectionEnabled, &reflectionInvalid);
    }
    if (reflectionInvalid) {
        warnings.push_back(PathToUtf8(path) + ": environment reflection is not a boolean");
    }
    bool cubemapReflectionInvalid = false;
    out.cubemapReflectionEnabled =
        ini.GetBool(baseSection, "EnableCubemapReflection", out.cubemapReflectionEnabled,
                    &cubemapReflectionInvalid);
    if (cubemapReflectionInvalid) {
        warnings.push_back(PathToUtf8(path) +
                           ": EnableCubemapReflection is not a boolean");
    }
    if (ini.HasKey(baseSection, "ReflectionIntensityMultiplier")) {
        out.reflectionIntensity =
            ini.GetFloat(baseSection, "ReflectionIntensityMultiplier",
                         out.reflectionIntensity, 0.0f, 100.0f, &clamped);
    } else if (ini.HasKey(baseSection, "ReflectionIntensity")) {
        out.reflectionIntensity = ini.GetFloat(baseSection, "ReflectionIntensity",
                                               out.reflectionIntensity, 0.0f, 100.0f, &clamped);
    } else if (ini.HasKey(baseSection, "EnvironmentReflectionIntensity")) {
        out.reflectionIntensity =
            ini.GetFloat(baseSection, "EnvironmentReflectionIntensity",
                         out.reflectionIntensity, 0.0f, 100.0f, &clamped);
    } else if (ini.HasKey("Reflection", "Intensity")) {
        out.reflectionIntensity = ini.GetFloat("Reflection", "Intensity",
                                               out.reflectionIntensity, 0.0f, 100.0f, &clamped);
    }
    if (clamped) {
        warnings.push_back(PathToUtf8(path) +
                           ": ReflectionIntensityMultiplier clamped to 0..100");
    }

    bool rimInvalid = false;
    if (ini.HasKey("RimLight", "Enabled")) {
        out.rimEnabled = ini.GetBool("RimLight", "Enabled", out.rimEnabled, &rimInvalid);
        if (rimInvalid) warnings.push_back(PathToUtf8(path) + ": [RimLight] Enabled is not a boolean");
    }
    out.rimLight = ini.GetBool(baseSection, "RimLight", out.rimLight, &rimInvalid);
    if (rimInvalid) warnings.push_back(PathToUtf8(path) + ": RimLight is not a boolean");

    bool normalRimInvalid = false;
    out.rimLight = ini.GetBool("RimLight", "NormalRimLight", out.rimLight, &normalRimInvalid);
    if (normalRimInvalid) {
        warnings.push_back(PathToUtf8(path) + ": [RimLight] NormalRimLight is not a boolean");
    }
    out.rimLight = ini.GetBool("RimLight", "NormalRim", out.rimLight, &normalRimInvalid);
    if (normalRimInvalid) {
        warnings.push_back(PathToUtf8(path) + ": [RimLight] NormalRim is not a boolean");
    }
    bool directionalRimInvalid = false;
    out.directionalRimLight = ini.GetBool("RimLight", "DirectionalRimLight",
                                          out.directionalRimLight, &directionalRimInvalid);
    if (directionalRimInvalid) {
        warnings.push_back(PathToUtf8(path) +
                           ": [RimLight] DirectionalRimLight is not a boolean");
    }
    out.directionalRimLight = ini.GetBool("RimLight", "DirectionalRim",
                                          out.directionalRimLight, &directionalRimInvalid);
    if (directionalRimInvalid) {
        warnings.push_back(PathToUtf8(path) +
                           ": [RimLight] DirectionalRim is not a boolean");
    }
    bool sunlightRimInvalid = false;
    out.sunlightRimlight =
        ini.GetBool("RimLight", "SunlightRimlight", out.sunlightRimlight, &sunlightRimInvalid);
    if (sunlightRimInvalid) {
        warnings.push_back(PathToUtf8(path) +
                           ": [RimLight] SunlightRimlight is not a boolean");
    }
    out.rimIntensity = ini.GetFloat("RimLight", "Intensity", out.rimIntensity, 0.0f, 16.0f,
                                    &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight Intensity clamped to 0..16");
    out.rimExponent = ini.GetFloat("RimLight", "Exponent", out.rimExponent, 0.25f, 16.0f,
                                   &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight Exponent clamped to 0.25..16");
    out.directionalMinWidth =
        ini.GetFloat("RimLight", "MinWidth", out.directionalMinWidth, 0.0f, 256.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight MinWidth clamped to 0..256");
    out.directionalMaxWidth =
        ini.GetFloat("RimLight", "MaxWidth", out.directionalMaxWidth, 0.0f, 256.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight MaxWidth clamped to 0..256");
    if (out.directionalMinWidth > out.directionalMaxWidth) {
        std::swap(out.directionalMinWidth, out.directionalMaxWidth);
        warnings.push_back(PathToUtf8(path) + ": RimLight MinWidth > MaxWidth; values swapped");
    }
    out.directionalWidthCurve =
        ini.GetFloat("RimLight", "WidthCurve", out.directionalWidthCurve, 0.01f, 16.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight WidthCurve clamped");
    out.directionalMinIntensity =
        ini.GetFloat("RimLight", "MinIntensity", out.directionalMinIntensity, 0.0f, 16.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight MinIntensity clamped");
    out.directionalMaxIntensity =
        ini.GetFloat("RimLight", "MaxIntensity", out.directionalMaxIntensity, 0.0f, 16.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight MaxIntensity clamped");
    if (out.directionalMinIntensity > out.directionalMaxIntensity) {
        std::swap(out.directionalMinIntensity, out.directionalMaxIntensity);
        warnings.push_back(PathToUtf8(path) +
                           ": RimLight MinIntensity > MaxIntensity; values swapped");
    }
    out.directionalIntensityCurve =
        ini.GetFloat("RimLight", "IntensityCurve", out.directionalIntensityCurve, 0.01f, 16.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight IntensityCurve clamped");
    out.directionalMinSaturation =
        ini.GetFloat("RimLight", "MinSaturation", out.directionalMinSaturation, 0.0f, 100.0f,
                     &clamped);
    if (clamped) {
        warnings.push_back(PathToUtf8(path) + ": RimLight MinSaturation clamped to 0..100");
    }
    out.directionalMaxSaturation =
        ini.GetFloat("RimLight", "MaxSaturation", out.directionalMaxSaturation, 0.0f, 100.0f,
                     &clamped);
    if (clamped) {
        warnings.push_back(PathToUtf8(path) + ": RimLight MaxSaturation clamped to 0..100");
    }
    if (out.directionalMinSaturation > out.directionalMaxSaturation) {
        std::swap(out.directionalMinSaturation, out.directionalMaxSaturation);
        warnings.push_back(PathToUtf8(path) +
                           ": RimLight MinSaturation > MaxSaturation; values swapped");
    }
    out.directionalSaturationCurve =
        ini.GetFloat("RimLight", "SaturationCurve", out.directionalSaturationCurve, 0.01f, 16.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight SaturationCurve clamped");
    out.rimSdfRange =
        ini.GetFloat("RimLight", "SDFRange", out.rimSdfRange, 1.0f, 256.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RimLight SDFRange clamped to 1..256");

    bool bloomInvalid = false;
    out.bloomEnabled = ini.GetBool("Bloom", "Enabled", out.bloomEnabled, &bloomInvalid);
    if (bloomInvalid) warnings.push_back(PathToUtf8(path) + ": [Bloom] Enabled is not a boolean");
    out.bloomRadius = ini.GetFloat("Bloom", "Radius", out.bloomRadius, 0.0f, 64.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom Radius clamped to 0..64");
    out.bloomMinIntensity =
        ini.GetFloat("Bloom", "MinIntensity", out.bloomMinIntensity, 0.0f, 16.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom MinIntensity clamped");
    out.bloomMaxIntensity =
        ini.GetFloat("Bloom", "MaxIntensity", out.bloomMaxIntensity, 0.0f, 16.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom MaxIntensity clamped");
    out.bloomIntensityCurve =
        ini.GetFloat("Bloom", "IntensityCurve", out.bloomIntensityCurve, 0.01f, 16.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom IntensityCurve clamped");
    out.bloomMinSaturation =
        ini.GetFloat("Bloom", "MinSaturation", out.bloomMinSaturation, 0.0f, 100.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom MinSaturation clamped to 0..100");
    out.bloomMaxSaturation =
        ini.GetFloat("Bloom", "MaxSaturation", out.bloomMaxSaturation, 0.0f, 100.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom MaxSaturation clamped to 0..100");
    out.bloomSaturationCurve =
        ini.GetFloat("Bloom", "SaturationCurve", out.bloomSaturationCurve, 0.01f, 16.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Bloom SaturationCurve clamped");
    if (out.bloomMaxIntensity < out.bloomMinIntensity) {
        std::swap(out.bloomMinIntensity, out.bloomMaxIntensity);
        warnings.push_back(PathToUtf8(path) + ": Bloom MinIntensity > MaxIntensity; swapped");
    }
    if (out.bloomMaxSaturation < out.bloomMinSaturation) {
        std::swap(out.bloomMinSaturation, out.bloomMaxSaturation);
        warnings.push_back(PathToUtf8(path) + ": Bloom MinSaturation > MaxSaturation; swapped");
    }

    bool glowInvalid = false;
    clamped = false;
    out.glowEnabled = ini.GetBool("Glow", "Enabled", out.glowEnabled, &glowInvalid);
    if (glowInvalid) {
        warnings.push_back(PathToUtf8(path) + ": [Glow] Enabled is not a boolean");
    }
    if (ini.HasKey("Glow", "Multiplier")) {
        clamped = false;
        out.glowMultiplier =
            ini.GetFloat("Glow", "Multiplier", out.glowMultiplier, 0.0f, 64.0f, &clamped);
    } else if (ini.HasKey("Glow", "Intensity")) {
        clamped = false;
        out.glowMultiplier =
            ini.GetFloat("Glow", "Intensity", out.glowMultiplier, 0.0f, 64.0f, &clamped);
    }
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Glow Multiplier clamped to 0..64");
    clamped = false;
    out.glowExposure =
        ini.GetFloat("Glow", "Exposure", out.glowExposure, 0.0f, 16.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Glow Exposure clamped to 0..16");
    clamped = false;
    out.glowToneMappingExposure =
        ini.GetFloat("Glow", "ToneMappingExposure", out.glowToneMappingExposure, 0.0f, 16.0f,
                     &clamped);
    if (clamped) {
        warnings.push_back(PathToUtf8(path) + ": Glow ToneMappingExposure clamped to 0..16");
    }

    const bool glowHasStart = ini.HasKey("Glow", "StartTime");
    const bool glowHasFull = ini.HasKey("Glow", "FullTime");
    const bool glowHasFade = ini.HasKey("Glow", "FadeStartTime");
    const bool glowHasEnd = ini.HasKey("Glow", "EndTime");
    const int glowTimeKeyCount =
        static_cast<int>(glowHasStart) + static_cast<int>(glowHasFull) +
        static_cast<int>(glowHasFade) + static_cast<int>(glowHasEnd);
    out.glowTimeEnabled = glowTimeKeyCount > 0;
    if (out.glowTimeEnabled) {
        clamped = false;
        out.glowStartTime =
            ini.GetFloat("Glow", "StartTime", out.glowStartTime, 0.0f, 24.0f, &clamped);
        if (clamped) warnings.push_back(PathToUtf8(path) + ": Glow StartTime clamped to 0..24");
        clamped = false;
        out.glowFullTime =
            ini.GetFloat("Glow", "FullTime", out.glowFullTime, 0.0f, 24.0f, &clamped);
        if (clamped) warnings.push_back(PathToUtf8(path) + ": Glow FullTime clamped to 0..24");
        clamped = false;
        out.glowFadeStartTime =
            ini.GetFloat("Glow", "FadeStartTime", out.glowFadeStartTime, 0.0f, 24.0f, &clamped);
        if (clamped) {
            warnings.push_back(PathToUtf8(path) + ": Glow FadeStartTime clamped to 0..24");
        }
        clamped = false;
        out.glowEndTime =
            ini.GetFloat("Glow", "EndTime", out.glowEndTime, 0.0f, 24.0f, &clamped);
        if (clamped) warnings.push_back(PathToUtf8(path) + ": Glow EndTime clamped to 0..24");
        if (glowTimeKeyCount != 4) {
            warnings.push_back(PathToUtf8(path) +
                               ": [Glow] time schedule is incomplete; missing keys use default "
                               "19/20/5/6");
        }
    }

    bool refractionInvalid = false;
    out.refractionExplicit =
        ini.HasKey("Refraction", "Enabled") || ini.HasKey("Refraction", "RefractionEnabled") ||
        ini.HasKey(baseSection, "RefractionEnabled");
    if (ini.HasKey("Refraction", "Enabled")) {
        out.refractionEnabled = ini.GetBool("Refraction", "Enabled", out.refractionEnabled,
                                            &refractionInvalid);
    } else if (ini.HasKey("Refraction", "RefractionEnabled")) {
        out.refractionEnabled = ini.GetBool("Refraction", "RefractionEnabled",
                                            out.refractionEnabled, &refractionInvalid);
    } else {
        out.refractionEnabled = ini.GetBool(baseSection, "RefractionEnabled",
                                            out.refractionEnabled, &refractionInvalid);
    }
    if (refractionInvalid) {
        warnings.push_back(PathToUtf8(path) + ": Refraction Enabled is not a boolean");
    }
    bool refractionStrengthSet = false;
    if (ini.HasKey(glassSection, "RefractionStrengthMultiplier")) {
        bool multiplierClamped = false;
        const float multiplier =
            ini.GetFloat(glassSection, "RefractionStrengthMultiplier", 1.0f, 0.0f, 64.0f,
                         &multiplierClamped);
        out.refractionStrength = multiplier;
        if (multiplierClamped) {
            warnings.push_back(PathToUtf8(path) +
                               ": RefractionStrengthMultiplier clamped to 0..64");
        }
        refractionStrengthSet = true;
    } else if (ini.HasKey(glassSection, "RefractionStrength")) {
        out.refractionStrength =
            ini.GetFloat(glassSection, "RefractionStrength", out.refractionStrength, 0.0f, 64.0f,
                         &clamped);
        refractionStrengthSet = true;
    } else if (ini.HasKey(glassSection, "RefractionMultiplier")) {
        float multiplier = ini.GetFloat(glassSection, "RefractionMultiplier", 1.0f, 0.0f, 16.0f,
                                        &clamped);
        out.refractionStrength = std::clamp(8.0f * multiplier, 0.0f, 64.0f);
        refractionStrengthSet = true;
    } else if (ini.HasKey("Refraction", "RefractionMultiplier")) {
        float multiplier = ini.GetFloat("Refraction", "RefractionMultiplier", 1.0f, 0.0f, 16.0f,
                                        &clamped);
        out.refractionStrength = std::clamp(8.0f * multiplier, 0.0f, 64.0f);
        refractionStrengthSet = true;
    } else if (ini.HasKey("Refraction", "Strength")) {
        out.refractionStrength =
            ini.GetFloat("Refraction", "Strength", out.refractionStrength, 0.0f, 64.0f,
                         &clamped);
        refractionStrengthSet = true;
    } else if (ini.HasKey(baseSection, "RefractionStrength")) {
        out.refractionStrength =
            ini.GetFloat(baseSection, "RefractionStrength", out.refractionStrength, 0.0f, 64.0f,
                         &clamped);
        refractionStrengthSet = true;
    }
    if (clamped) warnings.push_back(PathToUtf8(path) + ": RefractionStrength clamped to 0..64");
    (void)refractionStrengthSet;

    bool glassInvalid = false;
    out.glassExplicit =
        ini.HasKey(glassSection, "Enabled") || ini.HasKey(glassSection, "GlassEnabled") ||
        ini.HasKey(baseSection, "GlassEnabled");
    if (ini.HasKey(glassSection, "Enabled")) {
        out.glassEnabled = ini.GetBool(glassSection, "Enabled", out.glassEnabled, &glassInvalid);
    } else if (ini.HasKey(glassSection, "GlassEnabled")) {
        out.glassEnabled =
            ini.GetBool(glassSection, "GlassEnabled", out.glassEnabled, &glassInvalid);
    } else if (ini.HasKey(baseSection, "GlassEnabled")) {
        out.glassEnabled =
            ini.GetBool(baseSection, "GlassEnabled", out.glassEnabled, &glassInvalid);
    }
    if (glassInvalid) {
        warnings.push_back(PathToUtf8(path) + ": Glass Enabled is not a boolean");
    }
    if (ini.HasKey(glassSection, "Metallic") || ini.HasKey(glassSection, "Roughness") ||
        ini.HasKey(glassSection, "AO") || ini.HasKey(glassSection, "Brightness")) {
        warnings.push_back(PathToUtf8(path) +
                           ": glass Metallic/Roughness/AO/Brightness are deprecated; use "
                           "MetallicMultiplier/RoughnessMultiplier/AOMultiplier/BrightnessMultiplier");
    }
    bool glassReflectionInvalid = false;
    out.glassReflectionEnabled =
        ini.GetBool(glassSection, "ReflectionEnabled", out.glassReflectionEnabled,
                    &glassReflectionInvalid);
    if (ini.HasKey(glassSection, "EnableEnvironmentReflection")) {
        out.glassReflectionEnabled =
            ini.GetBool(glassSection, "EnableEnvironmentReflection", out.glassReflectionEnabled,
                        &glassReflectionInvalid);
    } else if (ini.HasKey(glassSection, "EnvironmentReflection")) {
        out.glassReflectionEnabled =
            ini.GetBool(glassSection, "EnvironmentReflection", out.glassReflectionEnabled,
                        &glassReflectionInvalid);
    }
    if (glassReflectionInvalid) {
        warnings.push_back(PathToUtf8(path) +
                           ": glass EnableEnvironmentReflection is not a boolean");
    }
    bool glassCubemapReflectionInvalid = false;
    out.glassCubemapReflectionEnabled =
        ini.GetBool(glassSection, "EnableCubemapReflection",
                    out.glassCubemapReflectionEnabled, &glassCubemapReflectionInvalid);
    if (glassCubemapReflectionInvalid) {
        warnings.push_back(PathToUtf8(path) +
                           ": glass EnableCubemapReflection is not a boolean");
    }
    out.glassMetallicMultiplier =
        ini.GetFloat(glassSection, "MetallicMultiplier", out.glassMetallicMultiplier, 0.0f, 8.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": glass MetallicMultiplier clamped to 0..8");
    out.glassRoughnessMultiplier =
        ini.GetFloat(glassSection, "RoughnessMultiplier", out.glassRoughnessMultiplier, 0.0f,
                     8.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": glass RoughnessMultiplier clamped to 0..8");
    out.glassAOMultiplier =
        ini.GetFloat(glassSection, "AOMultiplier", out.glassAOMultiplier, 0.0f, 8.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": glass AOMultiplier clamped to 0..8");
    out.glassBrightnessMultiplier =
        ini.GetFloat(glassSection, "BrightnessMultiplier", out.glassBrightnessMultiplier, 0.0f,
                     std::numeric_limits<float>::max(), &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": glass BrightnessMultiplier clamped to >= 0");
    out.glassBaseColorMultiplier =
        ini.GetFloat(glassSection, "BaseColorMultiplier", out.glassBaseColorMultiplier, 0.0f,
                     8.0f, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": glass BaseColorMultiplier clamped to 0..8");
    out.glassSpecularAAStrength =
        ini.GetFloat(glassSection, "SpecularAAStrength", out.glassSpecularAAStrength, 0.0f, 8.0f,
                     &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": glass SpecularAAStrength clamped to 0..8");
    if (ini.HasKey(glassSection, "NormalStrengthMultiplier")) {
        out.glassNormalStrength =
            ini.GetFloat(glassSection, "NormalStrengthMultiplier", out.glassNormalStrength,
                         0.0f, 8.0f, &clamped);
    } else if (ini.HasKey(glassSection, "NormalStrength")) {
        out.glassNormalStrength =
            ini.GetFloat(glassSection, "NormalStrength", out.glassNormalStrength, 0.0f, 8.0f,
                         &clamped);
    }
    if (clamped) {
        warnings.push_back(PathToUtf8(path) + ": Glass NormalStrengthMultiplier clamped to 0..8");
    }
    bool refractUIInvalid = false;
    if (ini.HasKey(glassSection, "RefractUI")) {
        out.glassRefractUI =
            ini.GetBool(glassSection, "RefractUI", out.glassRefractUI, &refractUIInvalid);
    } else if (ini.HasKey(glassSection, "RefractionAffectsUI")) {
        out.glassRefractUI = ini.GetBool(glassSection, "RefractionAffectsUI", out.glassRefractUI,
                                         &refractUIInvalid);
    }
    if (refractUIInvalid) {
        warnings.push_back(PathToUtf8(path) + ": Glass RefractUI is not a boolean");
    }
    if (ini.HasKey(glassSection, "ReflectionIntensityMultiplier")) {
        out.glassReflectionIntensity =
            ini.GetFloat(glassSection, "ReflectionIntensityMultiplier",
                         out.glassReflectionIntensity, 0.0f, 100.0f, &clamped);
    } else if (ini.HasKey(glassSection, "ReflectionIntensity")) {
        out.glassReflectionIntensity =
            ini.GetFloat(glassSection, "ReflectionIntensity", out.glassReflectionIntensity, 0.0f,
                         100.0f, &clamped);
    } else if (ini.HasKey(baseSection, "GlassReflectionIntensity")) {
        out.glassReflectionIntensity =
            ini.GetFloat(baseSection, "GlassReflectionIntensity", out.glassReflectionIntensity,
                         0.0f, 100.0f, &clamped);
    }
    if (clamped) {
        warnings.push_back(PathToUtf8(path) +
                           ": Glass ReflectionIntensityMultiplier clamped to 0..100");
    }

    out.identityTxdName = TrimAscii(ini.GetString("Identity", "TxdName", ""));
    if (out.identityTxdName.empty()) {
        out.identityTxdName = TrimAscii(ini.GetString("Identity", "Txd", ""));
    }
    out.identityTextureName = TrimAscii(ini.GetString("Identity", "TextureName", ""));
    if (out.identityTextureName.empty()) {
        out.identityTextureName = TrimAscii(ini.GetString("Identity", "Texture", ""));
    }
    out.identityTxdTextures =
        SplitIdentityList(ini.GetString("Identity", "TxdTexture", ""));
    out.identitySourcePaths.clear();
    for (const auto& sourceValue : SplitIdentityList(ini.GetString("Identity", "SourcePath", ""))) {
        const std::string normalized = NormalizeIdentityPath(sourceValue);
        if (!normalized.empty()) {
            out.identitySourcePaths.push_back(normalized);
        }
    }
    out.identitySourcePathPrefixes.clear();
    std::string prefixText = ini.GetString("Identity", "SourcePathPrefix", "");
    if (prefixText.empty()) {
        prefixText = ini.GetString("Identity", "SourcePathPrefixes", "");
    }
    for (const auto& prefixValue : SplitIdentityList(prefixText)) {
        std::string normalized = NormalizeIdentityPath(prefixValue);
        if (normalized.empty()) {
            continue;
        }
        if (normalized.back() != '/') {
            normalized.push_back('/');
        }
        out.identitySourcePathPrefixes.push_back(std::move(normalized));
    }
    out.identityResourceHashes.clear();
    for (const auto& value : SplitIdentityList(ini.GetString("Identity", "ResourceHash", ""))) {
        std::uint64_t hash = 0;
        if (ParseIdentityHash(value, hash)) {
            out.identityResourceHashes.push_back(hash);
        } else {
            warnings.push_back(PathToUtf8(path) + ": invalid Identity ResourceHash '" + value + "'");
        }
    }
    out.identityContentHashes.clear();
    for (const auto& value : SplitIdentityList(ini.GetString("Identity", "ContentHash", ""))) {
        std::uint64_t hash = 0;
        if (ParseIdentityHash(value, hash)) {
            out.identityContentHashes.push_back(hash);
        } else {
            warnings.push_back(PathToUtf8(path) + ": invalid Identity ContentHash '" + value + "'");
        }
    }
    out.identityPriority =
        ini.GetInt("Identity", "Priority", out.identityPriority, -1000, 1000, &clamped);
    if (clamped) warnings.push_back(PathToUtf8(path) + ": Identity Priority clamped to -1000..1000");
    bool excludeInvalid = false;
    out.exclude = ini.GetBool("Identity", "Exclude", out.exclude, &excludeInvalid);
    if (excludeInvalid) {
        warnings.push_back(PathToUtf8(path) + ": Identity Exclude is not a boolean");
    }

    out.metallic = std::clamp(out.metallic, 0.0f, 1.0f);
    out.roughness = std::clamp(out.roughness, 0.0f, 1.0f);

    return true;
}

} // namespace uipbr
