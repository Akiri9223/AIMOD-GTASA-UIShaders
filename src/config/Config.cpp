#include "config/Config.h"

#include "common/StringUtil.h"
#include "config/IniFile.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <string_view>

namespace uipbr {
namespace {

int NormalizeResolution(int value) {
    constexpr std::array<int, 6> allowed{64, 128, 256, 512, 1024, 2048};
    int best = 256;
    int bestDistance = 0x7fffffff;
    for (const int candidate : allowed) {
        const int distance = std::abs(candidate - value);
        if (distance < bestDistance) {
            best = candidate;
            bestDistance = distance;
        }
    }
    return best;
}

DebugViewMode ParseDebugViewMode(const std::string& value, bool& invalid) {
    invalid = false;
    const std::string lower = ToLowerAscii(TrimAscii(value));
    if (lower.empty() || lower == "full" || lower == "pbr" || lower == "e") {
        return DebugViewMode::Full;
    }
    if (lower == "base" || lower == "basecolor" || lower == "albedo" || lower == "a") {
        return DebugViewMode::BaseColor;
    }
    if (lower == "normal" || lower == "b") {
        return DebugViewMode::Normal;
    }
    if (lower == "environment" || lower == "env" || lower == "reflection") {
        return DebugViewMode::Reflection;
    }
    if (lower == "ambient" || lower == "ambientlight") {
        return DebugViewMode::AmbientLight;
    }
    if (lower == "pbrlight") {
        return DebugViewMode::PBRLight;
    }
    if (lower == "pbrlightdiffuse") {
        return DebugViewMode::PBRLightDiffuse;
    }
    if (lower == "pbrlightspecular") {
        return DebugViewMode::PBRLightSpecular;
    }
    if (lower == "pbrroughness" || lower == "roughness" || lower == "rough") {
        return DebugViewMode::PBRRoughness;
    }
    if (lower == "pbrmetallic" || lower == "metallic" || lower == "metal") {
        return DebugViewMode::PBRMetallic;
    }
    if (lower == "pbrroughnessraw" || lower == "roughnessraw") {
        return DebugViewMode::PBRRoughnessRaw;
    }
    if (lower == "pbrroughnessfiltered" || lower == "roughnessfiltered") {
        return DebugViewMode::PBRRoughnessFiltered;
    }
    if (lower == "pbrroughnessaa" || lower == "roughnessaa") {
        return DebugViewMode::PBRRoughnessAA;
    }
    if (lower == "pbrroughnessvariance" || lower == "roughnessvariance") {
        return DebugViewMode::PBRRoughnessVariance;
    }
    if (lower == "pbrlightspecularbeforeaa" || lower == "specularbeforeaa" ||
        lower == "lightspecularbeforeaa") {
        return DebugViewMode::PBRLightSpecularBeforeAA;
    }
    if (lower == "pbrlightspecularafteraa" || lower == "specularafteraa" ||
        lower == "lightspecularafteraa") {
        return DebugViewMode::PBRLightSpecularAfterAA;
    }
    if (lower == "glass" || lower == "glasscolor") {
        return DebugViewMode::GlassColor;
    }
    if (lower == "glassopacity") {
        return DebugViewMode::GlassOpacity;
    }
    if (lower == "glassroughness") {
        return DebugViewMode::GlassRoughness;
    }
    if (lower == "glassmetallic") {
        return DebugViewMode::GlassMetallic;
    }
    if (lower == "glassspecular" || lower == "glassspecularmask" ||
        lower == "glassmask") {
        return DebugViewMode::GlassSpecularMask;
    }
    if (lower == "glassnormal") {
        return DebugViewMode::GlassNormal;
    }
    if (lower == "glassambientlight" || lower == "glassambient") {
        return DebugViewMode::GlassAmbientLight;
    }
    if (lower == "glasslight") {
        return DebugViewMode::GlassLight;
    }
    if (lower == "glasslightdiffuse") {
        return DebugViewMode::GlassLightDiffuse;
    }
    if (lower == "glasslightspecular") {
        return DebugViewMode::GlassLightSpecular;
    }
    if (lower == "glassreflection" || lower == "glassenvreflection" ||
        lower == "glassenvironmentreflection") {
        return DebugViewMode::GlassReflection;
    }
    if (lower == "rim" || lower == "rimlight") {
        return DebugViewMode::Rim;
    }
    if (lower == "directionalrim" || lower == "dirrim") {
        return DebugViewMode::DirectionalRim;
    }
    if (lower == "refraction" || lower == "refract") {
        return DebugViewMode::Refraction;
    }
    if (lower == "edgenormal" || lower == "rimnormal") {
        return DebugViewMode::EdgeNormal;
    }
    if (lower == "facing") {
        return DebugViewMode::Facing;
    }
    if (lower == "rimwidth") {
        return DebugViewMode::RimWidth;
    }
    if (lower == "edgedistance") {
        return DebugViewMode::EdgeDistance;
    }
    if (lower == "rimband") {
        return DebugViewMode::RimBand;
    }
    if (lower == "rimmask") {
        return DebugViewMode::RimMask;
    }
    if (lower == "bloom") {
        return DebugViewMode::Bloom;
    }
    if (lower == "cuberaw" || lower == "cube") {
        return DebugViewMode::CubeRaw;
    }
    if (lower == "reflectiondir" || lower == "reflectiondirection") {
        return DebugViewMode::ReflectionDir;
    }
    if (lower == "raydir" || lower == "ray") {
        return DebugViewMode::RayDir;
    }
    if (lower == "basenormal") {
        return DebugViewMode::BaseNormal;
    }
    invalid = true;
    return DebugViewMode::Full;
}

void AddWarning(std::vector<std::string>& warnings, const std::string& text) {
    warnings.push_back(text);
}

} // namespace

AppConfig AppConfig::Load(const std::filesystem::path& gameDirectory) {
    AppConfig config;
    config.rootDirectory = gameDirectory / L"UIShaders";
    config.configPath = config.rootDirectory / L"config.ini";
    config.materialsDirectory = config.rootDirectory / L"Materials";
    config.shaderPath = config.rootDirectory / L"UI_PBR.hlsl";
    config.logPath = config.rootDirectory / L"UIShaders.log";

    IniFile ini;
    if (!ini.Load(config.configPath)) {
        AddWarning(config.warnings, "config.ini missing; using built-in defaults");
        return config;
    }
    for (const auto& warning : ini.Warnings()) {
        AddWarning(config.warnings, "config.ini: " + warning);
    }

    bool clamped = false;
    bool invalid = false;

    config.general.enabled =
        ini.GetBool("General", "Enabled", config.general.enabled, &invalid);
    if (invalid) AddWarning(config.warnings, "[General] Enabled is not a boolean; default used");
    config.general.debugMode =
        ini.GetBool("General", "DebugMode", config.general.debugMode, &invalid);
    if (invalid) AddWarning(config.warnings, "[General] DebugMode is not a boolean; default used");
    config.general.debugViewMode =
        ParseDebugViewMode(ini.GetString("Debug", "ViewMode", "Full"), invalid);
    if (invalid) {
        AddWarning(config.warnings,
                   "[Debug] unknown ViewMode; use Full/Base/Normal/AmbientLight/Reflection/"
                   "PBRLight/PBRLightDiffuse/PBRLightSpecular or Glass*");
    }

    bool cubemapInvalid = false;
    config.cubemap.enableReflectionCapture =
        ini.GetBool("Cubemap", "EnableReflectionCapture",
                    config.cubemap.enableReflectionCapture, &cubemapInvalid);
    if (cubemapInvalid) {
        AddWarning(config.warnings, "[Cubemap] EnableReflectionCapture is not a boolean");
    }
    config.cubemap.resolution =
        ini.GetInt("Cubemap", "Resolution", config.cubemap.resolution, 64, 2048, &clamped);
    if (clamped) AddWarning(config.warnings, "[Cubemap] Resolution clamped to 64..2048");
    const int normalizedResolution = NormalizeResolution(config.cubemap.resolution);
    if (normalizedResolution != config.cubemap.resolution) {
        AddWarning(config.warnings, "[Cubemap] Resolution snapped to nearest supported size " +
                                       std::to_string(normalizedResolution));
        config.cubemap.resolution = normalizedResolution;
    }
    config.cubemap.captureDistance =
        ini.GetFloat("Cubemap", "CaptureDistance", config.cubemap.captureDistance, 0.1f, 10.0f,
                     &clamped);
    if (clamped) {
        AddWarning(config.warnings,
                   "[Cubemap] CaptureDistance clamped to skygfx envMapFarClipMult range 0.1..10");
    }

    config.lighting.maxPointLights =
        ini.GetInt("Lighting", "MaxPointLights", config.lighting.maxPointLights, 0, 8, &clamped);
    if (clamped) AddWarning(config.warnings, "[Lighting] MaxPointLights clamped to 0..8");
    config.lighting.maxVehicleLights =
        ini.GetInt("Lighting", "MaxVehicleLights", config.lighting.maxVehicleLights, 0, 4, &clamped);
    if (clamped) AddWarning(config.warnings, "[Lighting] MaxVehicleLights clamped to 0..4");
    config.lighting.maxSearchlights =
        ini.GetInt("Lighting", "MaxSearchlights", config.lighting.maxSearchlights, 0, 4, &clamped);
    if (clamped) AddWarning(config.warnings, "[Lighting] MaxSearchlights clamped to 0..4");
    if (ini.HasKey("Lighting", "MaxSunDirectionalLights")) {
        config.lighting.maxSunDirectionalLights =
            ini.GetInt("Lighting", "MaxSunDirectionalLights",
                       config.lighting.maxSunDirectionalLights, 0, 4, &clamped);
        if (clamped) {
            AddWarning(config.warnings, "[Lighting] MaxSunDirectionalLights clamped to 0..4");
        }
    } else {
        config.lighting.maxSunDirectionalLights =
            ini.GetInt("Lighting", "MaxDirectionalLights",
                       config.lighting.maxSunDirectionalLights, 0, 4, &clamped);
        if (clamped) {
            AddWarning(config.warnings, "[Lighting] MaxDirectionalLights clamped to 0..4");
        }
    }
    config.lighting.enablePointLights =
        ini.GetBool("Lighting", "EnablePointLights", config.lighting.enablePointLights, &invalid);
    if (invalid) AddWarning(config.warnings, "[Lighting] EnablePointLights is not a boolean");
    config.lighting.enableVehicleLights =
        ini.GetBool("Lighting", "EnableVehicleLights", config.lighting.enableVehicleLights, &invalid);
    if (invalid) AddWarning(config.warnings, "[Lighting] EnableVehicleLights is not a boolean");
    config.lighting.enableSearchlights =
        ini.GetBool("Lighting", "EnableSearchlights", config.lighting.enableSearchlights, &invalid);
    if (invalid) AddWarning(config.warnings, "[Lighting] EnableSearchlights is not a boolean");
    if (ini.HasKey("Lighting", "EnableSunDirectionalLights")) {
        config.lighting.enableSunDirectionalLights =
            ini.GetBool("Lighting", "EnableSunDirectionalLights",
                        config.lighting.enableSunDirectionalLights, &invalid);
        if (invalid) {
            AddWarning(config.warnings,
                       "[Lighting] EnableSunDirectionalLights is not a boolean");
        }
    } else if (ini.HasKey("Lighting", "EnableSunLight")) {
        config.lighting.enableSunDirectionalLights =
            ini.GetBool("Lighting", "EnableSunLight",
                        config.lighting.enableSunDirectionalLights, &invalid);
        if (invalid) AddWarning(config.warnings, "[Lighting] EnableSunLight is not a boolean");
    } else if (ini.HasKey("General", "EnableSunLight")) {
        config.lighting.enableSunDirectionalLights =
            ini.GetBool("General", "EnableSunLight",
                        config.lighting.enableSunDirectionalLights, &invalid);
        if (invalid) AddWarning(config.warnings, "[General] EnableSunLight is not a boolean");
    }
    config.lighting.enableAmbientLight =
        ini.GetBool("Lighting", "EnableAmbientLight", config.lighting.enableAmbientLight, &invalid);
    if (invalid) AddWarning(config.warnings, "[Lighting] EnableAmbientLight is not a boolean");

    // Practical safety ceiling only; the old 100 cap made high light-gain
    // configurations impossible. Kept finite so shader math cannot overflow.
    constexpr float kMaxLightingIntensity = 1000000.0f;
    auto readIntensity = [&](const char* key, float& value, const char* label) {
        value = ini.GetFloat("Lighting", key, value, 0.0f, kMaxLightingIntensity, &clamped);
        if (clamped) AddWarning(config.warnings, label);
    };
    if (ini.HasKey("Lighting", "PointLightsIntensityMultiplier")) {
        readIntensity("PointLightsIntensityMultiplier",
                      config.lighting.pointLightsIntensityMultiplier,
                      "[Lighting] PointLightsIntensityMultiplier clamped to 0..1000000");
    } else if (ini.HasKey("Lighting", "pointlightsintensitymultipilier")) {
        readIntensity("pointlightsintensitymultipilier",
                      config.lighting.pointLightsIntensityMultiplier,
                      "[Lighting] pointlightsintensitymultipilier clamped to 0..1000000");
    } else if (ini.HasKey("Lighting", "LightIntensityMultiplier")) {
        readIntensity("LightIntensityMultiplier",
                      config.lighting.pointLightsIntensityMultiplier,
                      "[Lighting] LightIntensityMultiplier (point lights) clamped to 0..1000000");
    } else {
        config.lighting.pointLightsIntensityMultiplier = ini.GetFloat(
            "Lighting", "PointLightsIntensityMultiplier",
            config.lighting.pointLightsIntensityMultiplier, 0.0f, kMaxLightingIntensity,
            &clamped);
    }
    if (ini.HasKey("Lighting", "AmbientIntensityMultiplier")) {
        readIntensity("AmbientIntensityMultiplier", config.lighting.ambientIntensity,
                      "[Lighting] AmbientIntensityMultiplier clamped to 0..1000000");
    } else {
        readIntensity("AmbientIntensity", config.lighting.ambientIntensity,
                      "[Lighting] AmbientIntensity (legacy) clamped to 0..1000000");
    }
    if (ini.HasKey("Lighting", "VehicleLightsIntensityMultiplier")) {
        readIntensity("VehicleLightsIntensityMultiplier",
                      config.lighting.vehicleLightsIntensity,
                      "[Lighting] VehicleLightsIntensityMultiplier clamped to 0..1000000");
    } else if (ini.HasKey("Lighting", "VehicleLightsIntensity")) {
        readIntensity("VehicleLightsIntensity", config.lighting.vehicleLightsIntensity,
                      "[Lighting] VehicleLightsIntensity (legacy) clamped to 0..1000000");
    } else {
        config.lighting.vehicleLightsIntensity = 1.0f;
    }
    if (ini.HasKey("Lighting", "SunDirectionalLightsIntensityMultiplier")) {
        readIntensity("SunDirectionalLightsIntensityMultiplier",
                      config.lighting.sunDirectionalLightsIntensity,
                      "[Lighting] SunDirectionalLightsIntensityMultiplier clamped to 0..1000000");
    } else if (ini.HasKey("Lighting", "SunDirectionalLightsIntensity")) {
        readIntensity("SunDirectionalLightsIntensity",
                      config.lighting.sunDirectionalLightsIntensity,
                      "[Lighting] SunDirectionalLightsIntensity (legacy) clamped to 0..1000000");
    } else {
        const float legacySun =
            ini.GetFloat("Lighting", "SunIntensity", 1.0f, 0.0f, kMaxLightingIntensity,
                         &clamped);
        if (clamped) {
            AddWarning(config.warnings, "[Lighting] SunIntensity clamped to 0..1000000");
        }
        const float legacyDirect =
            ini.GetFloat("Lighting", "DirectLightIntensity", 1.0f, 0.0f,
                         kMaxLightingIntensity, &clamped);
        if (clamped) {
            AddWarning(config.warnings, "[Lighting] DirectLightIntensity clamped to 0..1000000");
        }
        config.lighting.sunDirectionalLightsIntensity = legacySun * legacyDirect;
    }
    config.lighting.vehicleSpotInnerDegrees =
        ini.GetFloat("Lighting", "VehicleSpotInnerDegrees",
                     config.lighting.vehicleSpotInnerDegrees, 0.1f, 89.0f, &clamped);
    if (clamped) AddWarning(config.warnings, "[Lighting] VehicleSpotInnerDegrees clamped");
    config.lighting.vehicleSpotOuterDegrees =
        ini.GetFloat("Lighting", "VehicleSpotOuterDegrees",
                     config.lighting.vehicleSpotOuterDegrees, 0.2f, 89.9f, &clamped);
    if (clamped) AddWarning(config.warnings, "[Lighting] VehicleSpotOuterDegrees clamped");
    if (config.lighting.vehicleSpotInnerDegrees >= config.lighting.vehicleSpotOuterDegrees) {
        config.lighting.vehicleSpotInnerDegrees =
            std::max(0.1f, config.lighting.vehicleSpotOuterDegrees - 1.0f);
        AddWarning(config.warnings, "[Lighting] inner spot angle must be smaller than outer");
    }
    if (ini.HasKey("Lighting", "SearchlightsIntensityMultiplier")) {
        readIntensity("SearchlightsIntensityMultiplier", config.lighting.searchlightsIntensity,
                      "[Lighting] SearchlightsIntensityMultiplier clamped to 0..1000000");
    } else if (ini.HasKey("Lighting", "SearchlightsIntensity")) {
        readIntensity("SearchlightsIntensity", config.lighting.searchlightsIntensity,
                      "[Lighting] SearchlightsIntensity (legacy) clamped to 0..1000000");
    } else {
        readIntensity("SearchlightIntensity", config.lighting.searchlightsIntensity,
                      "[Lighting] SearchlightIntensity clamped to 0..1000000");
    }
    config.lighting.searchlightColor.x =
        ini.GetFloat("Lighting", "SearchlightColorR", config.lighting.searchlightColor.x, 0.0f, 1.0f);
    config.lighting.searchlightColor.y =
        ini.GetFloat("Lighting", "SearchlightColorG", config.lighting.searchlightColor.y, 0.0f, 1.0f);
    config.lighting.searchlightColor.z =
        ini.GetFloat("Lighting", "SearchlightColorB", config.lighting.searchlightColor.z, 0.0f, 1.0f);
    config.lighting.gamma =
        ini.GetFloat("Lighting", "Gamma", config.lighting.gamma, 1.0f, 3.0f, &clamped);
    if (clamped) AddWarning(config.warnings, "[Lighting] Gamma clamped to 1..3");

    config.virtualSurface.distance =
        ini.GetFloat("VirtualSurface", "Distance", config.virtualSurface.distance, 0.1f, 1000.0f,
                     &clamped);
    if (clamped) AddWarning(config.warnings, "[VirtualSurface] Distance clamped to 0.1..1000");
    config.virtualSurface.useCameraFacingPlane =
        ini.GetBool("VirtualSurface", "UseCameraFacingPlane",
                    config.virtualSurface.useCameraFacingPlane, &invalid);
    if (invalid) AddWarning(config.warnings, "[VirtualSurface] UseCameraFacingPlane is not a boolean");

    config.performance.maxMaterialCount =
        ini.GetInt("Performance", "MaxMaterialCount", config.performance.maxMaterialCount, 1, 4096,
                   &clamped);
    if (clamped) AddWarning(config.warnings, "[Performance] MaxMaterialCount clamped to 1..4096");
    config.performance.maxTextureCache =
        ini.GetInt("Performance", "MaxTextureCache", config.performance.maxTextureCache, 1, 8192,
                   &clamped);
    if (clamped) AddWarning(config.warnings, "[Performance] MaxTextureCache clamped to 1..8192");
    config.performance.enableShaderCache =
        ini.GetBool("Performance", "EnableShaderCache", config.performance.enableShaderCache,
                    &invalid);
    if (invalid) AddWarning(config.warnings, "[Performance] EnableShaderCache is not a boolean");

    config.ui.monitorD3D9 = ini.GetBool("UI", "MonitorD3D9", config.ui.monitorD3D9, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] MonitorD3D9 is not a boolean");
    config.ui.textureIdentity =
        ini.GetBool("UI", "TextureIdentity", config.ui.textureIdentity, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] TextureIdentity is not a boolean");
    config.ui.applyDirect3D =
        ini.GetBool("UI", "ApplyDirect3D", config.ui.applyDirect3D, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] ApplyDirect3D is not a boolean");
    config.ui.applyDirectVertexBuffer =
        ini.GetBool("UI", "ApplyDirectVertexBuffer", config.ui.applyDirectVertexBuffer, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] ApplyDirectVertexBuffer is not a boolean");
    config.ui.requireBackbufferForDirect =
        ini.GetBool("UI", "RequireBackbufferForDirect", config.ui.requireBackbufferForDirect,
                    &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] RequireBackbufferForDirect is not a boolean");
    config.ui.useDefaultMaterial =
        ini.GetBool("UI", "UseDefaultMaterial", config.ui.useDefaultMaterial, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] UseDefaultMaterial is not a boolean");
    config.ui.useDefaultMaterialIm2D =
        ini.GetBool("UI", "UseDefaultMaterialIm2D", config.ui.useDefaultMaterialIm2D, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] UseDefaultMaterialIm2D is not a boolean");
    config.ui.monitorHookMask = static_cast<std::uint32_t>(ini.GetInt(
        "UI", "MonitorHookMask", static_cast<int>(config.ui.monitorHookMask), 0, 0x7FFFFFFF,
        &clamped));
    if (clamped) AddWarning(config.warnings, "[UI] MonitorHookMask clamped to 0..2147483647");
    config.ui.minConfidence =
        ini.GetInt("UI", "MinConfidence", config.ui.minConfidence, 0, 100, &clamped);
    if (clamped) AddWarning(config.warnings, "[UI] MinConfidence clamped to 0..100");
    config.ui.log = ini.GetBool("UI", "Log", config.ui.log, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] Log is not a boolean");
    config.ui.logConfirmed = ini.GetBool("UI", "LogConfirmed", config.ui.logConfirmed, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] LogConfirmed is not a boolean");
    config.ui.logProbable = ini.GetBool("UI", "LogProbable", config.ui.logProbable, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] LogProbable is not a boolean");
    config.ui.logUnknown = ini.GetBool("UI", "LogUnknown", config.ui.logUnknown, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] LogUnknown is not a boolean");
    config.ui.logNonUi = ini.GetBool("UI", "LogNonUI", config.ui.logNonUi, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] LogNonUI is not a boolean");
    config.ui.logTextures = ini.GetBool("UI", "LogTextures", config.ui.logTextures, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] LogTextures is not a boolean");
    config.ui.logMaterials = ini.GetBool("UI", "LogMaterials", config.ui.logMaterials, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] LogMaterials is not a boolean");
    config.ui.maxLogsPerSecond = ini.GetInt("UI", "MaxLogsPerSecond", config.ui.maxLogsPerSecond, 1,
                                           100, &clamped);
    if (clamped) AddWarning(config.warnings, "[UI] MaxLogsPerSecond clamped to 1..100");
    config.ui.contentHash = ini.GetBool("UI", "ContentHash", config.ui.contentHash, &invalid);
    if (invalid) AddWarning(config.warnings, "[UI] ContentHash is not a boolean");
    config.ui.maxHashResolution =
        ini.GetInt("UI", "MaxHashResolution", config.ui.maxHashResolution, 64, 4096, &clamped);
    if (clamped) AddWarning(config.warnings, "[UI] MaxHashResolution clamped to 64..4096");
    config.ui.maxIdentities =
        ini.GetInt("UI", "MaxIdentities", config.ui.maxIdentities, 64, 65536, &clamped);
    if (clamped) AddWarning(config.warnings, "[UI] MaxIdentities clamped to 64..65536");

    return config;
}

bool AppConfig::WriteDefault(const std::filesystem::path& path) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream stream(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!stream.is_open()) {
        return false;
    }

    stream << R"INI(; UIShaders - GTA San Andreas UI PBR
; All values are validated at startup. Invalid values fall back to the default.
; Material folders: UIShaders/Materials/<TXD name>/<texture name>/
; Supported files: normal.png roughness.png metallic.png ao.png glowmap.png
; Optional rim mask: rimlight.png (alias rim.png), black=no rim, white=max rim
; Optional per-material overrides: material.ini

[General]
Enabled=1
DebugMode=0

[Cubemap]
; Master switch for realtime skygfx-style reflection capture. When 0,
; EnableEnvironmentReflection cannot use realtime reflection; fixed
; cubemap.png/glasscubemap.png reflection remains available.
EnableReflectionCapture=0
; skygfx Env vehicle pipeline style real-time reflection: one 2D sphere-map
; rendered from the game camera. Fixed per-material cubemap.png is separate
; and was not changed.
; skygfx envMapFarClipMult: reflection sphere radius = 60 * CaptureDistance.
CaptureDistance=1.0
; skygfx envMapSize: power-of-two 64..2048.
Resolution=256

[Lighting]
; GTA SA has five relevant light sources:
; ambient (timecyc), sun directional (timecyc sun core), CPointLights (point),
; vehicle lights (matched to vehicles), and searchlights (script + helicopter).
MaxPointLights=8
MaxVehicleLights=4
MaxSearchlights=2
MaxSunDirectionalLights=4
EnablePointLights=1
EnableVehicleLights=1
EnableSearchlights=1
EnableSunDirectionalLights=1
EnableAmbientLight=1
PointLightsIntensityMultiplier=1.0
AmbientIntensityMultiplier=1.0
VehicleLightsIntensityMultiplier=1.0
SunDirectionalLightsIntensityMultiplier=1.0
VehicleSpotInnerDegrees=15.0
VehicleSpotOuterDegrees=32.0
SearchlightsIntensityMultiplier=1.0
SearchlightColorR=1.0
SearchlightColorG=0.97
SearchlightColorB=0.88
Gamma=2.2

[VirtualSurface]
Distance=5.0
UseCameraFacingPlane=1

[Performance]
MaxMaterialCount=128
MaxTextureCache=256
EnableShaderCache=1

[UI]
; Runtime UI detection / texture identity settings.
; MonitorD3D9 is observation-only: it never replaces original Draw* calls.
; Default-off for stability; enable only for controlled diagnostics.
MonitorD3D9=0
TextureIdentity=1
; Experimental direct fixed-function adapter; disabled by default and not wired
; into the monitor in this build.
ApplyDirect3D=0
; Experimental Phase 6: also adapt compatible DrawPrimitive/DrawIndexedPrimitive
; vertex-buffer draws by copying CPU-readable buffers before PBR. Default 0.
ApplyDirectVertexBuffer=0
; Optional safety guard: only direct-adapt draws whose RenderTarget0 is the main
; backbuffer and that have no extra MRT targets. Default 0.
RequireBackbufferForDirect=0
; Use the safe default PBR material when no explicit identity/material matches.
; Only enabled paths (currently direct fixed-function UP / opt-in) use it.
UseDefaultMaterial=0
; Optional: also use the default PBR material for RenderWare Im2D UI that has
; no explicit material. Default 0 to preserve original HUD appearance/cost.
UseDefaultMaterialIm2D=0
; Bitmask of D3D9 hooks. Default 0 is safe: MonitorD3D9=1 installs no hooks.
; 0x1FFFFF enables all current hooks. See docs/UI_IDENTITY.md for the bit map.
MonitorHookMask=0
; Automatic classification requires at least this confidence (0..100).
MinConfidence=55
; Log only when Log=1; individual class filters allow Probable/Confirmed-only output.
Log=0
LogConfirmed=1
LogProbable=1
LogUnknown=0
LogNonUI=0
LogTextures=0
LogMaterials=0
MaxLogsPerSecond=4
; Content hashing is load-time-only and default-off for stability. GPU-only
; textures may remain hash-less instead of stalling the render thread.
ContentHash=0
MaxHashResolution=1024
MaxIdentities=4096

[Debug]
; Full / Base / Normal / AmbientLight / Reflection
; / SunDirectionalLight / PointLight / VehicleLight / SearchLight
; / Rim / DirectionalRim / Refraction / EdgeNormal / Facing / RimWidth
; / EdgeDistance / RimBand / RimMask / Bloom / CubeRaw / ReflectionDir / RayDir / BaseNormal
; / GlassColor / GlassOpacity / GlassRoughness / GlassMetallic / GlassSpecularMask
; / GlassNormal / GlassDirectSun / GlassDirectPoint / GlassDirectSpot / GlassCombinedSpecular / GlassReflection
ViewMode=Full
)INI";
    return stream.good();
}

const char* ToString(DebugViewMode mode) {
    switch (mode) {
    case DebugViewMode::BaseColor:
        return "Base";
    case DebugViewMode::Normal:
        return "Normal";
    case DebugViewMode::Reflection:
        return "Reflection";
    case DebugViewMode::AmbientLight:
        return "AmbientLight";
    case DebugViewMode::PBRLight:
        return "PBRLight";
    case DebugViewMode::PBRLightDiffuse:
        return "PBRLightDiffuse";
    case DebugViewMode::PBRLightSpecular:
        return "PBRLightSpecular";
    case DebugViewMode::PBRRoughness:
        return "PBRRoughness";
    case DebugViewMode::PBRMetallic:
        return "PBRMetallic";
    case DebugViewMode::PBRRoughnessRaw:
        return "PBRRoughnessRaw";
    case DebugViewMode::PBRRoughnessFiltered:
        return "PBRRoughnessFiltered";
    case DebugViewMode::PBRRoughnessAA:
        return "PBRRoughnessAA";
    case DebugViewMode::PBRRoughnessVariance:
        return "PBRRoughnessVariance";
    case DebugViewMode::PBRLightSpecularBeforeAA:
        return "PBRLightSpecularBeforeAA";
    case DebugViewMode::PBRLightSpecularAfterAA:
        return "PBRLightSpecularAfterAA";
    case DebugViewMode::GlassColor:
        return "GlassColor";
    case DebugViewMode::GlassOpacity:
        return "GlassOpacity";
    case DebugViewMode::GlassRoughness:
        return "GlassRoughness";
    case DebugViewMode::GlassMetallic:
        return "GlassMetallic";
    case DebugViewMode::GlassSpecularMask:
        return "GlassSpecularMask";
    case DebugViewMode::GlassNormal:
        return "GlassNormal";
    case DebugViewMode::GlassLight:
        return "GlassLight";
    case DebugViewMode::GlassLightDiffuse:
        return "GlassLightDiffuse";
    case DebugViewMode::GlassLightSpecular:
        return "GlassLightSpecular";
    case DebugViewMode::GlassAmbientLight:
        return "GlassAmbientLight";
    case DebugViewMode::GlassReflection:
        return "GlassReflection";
    case DebugViewMode::Rim:
        return "Rim";
    case DebugViewMode::DirectionalRim:
        return "DirectionalRim";
    case DebugViewMode::Refraction:
        return "Refraction";
    case DebugViewMode::EdgeNormal:
        return "EdgeNormal";
    case DebugViewMode::Facing:
        return "Facing";
    case DebugViewMode::RimWidth:
        return "RimWidth";
    case DebugViewMode::EdgeDistance:
        return "EdgeDistance";
    case DebugViewMode::RimBand:
        return "RimBand";
    case DebugViewMode::RimMask:
        return "RimMask";
    case DebugViewMode::Bloom:
        return "Bloom";
    case DebugViewMode::CubeRaw:
        return "CubeRaw";
    case DebugViewMode::ReflectionDir:
        return "ReflectionDir";
    case DebugViewMode::RayDir:
        return "RayDir";
    case DebugViewMode::BaseNormal:
        return "BaseNormal";
    case DebugViewMode::Full:
    default:
        return "Full";
    }
}

} // namespace uipbr
