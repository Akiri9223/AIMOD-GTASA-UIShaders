#include "common/StringUtil.h"
#include "config/Config.h"
#include "config/IniFile.h"
#include "environment/SphericalHarmonics.h"
#include "lighting/LightTypes.h"
#include "material/MaterialCatalog.h"
#include "render/GlowTimeline.h"
#include "runtime/TextureIdentity.h"
#include "runtime/UiIndex.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool condition, const char* expression, const char* file, int line) {
    if (condition) {
        return;
    }
    ++g_failures;
    std::cerr << file << ':' << line << ": CHECK failed: " << expression << '\n';
}

#define CHECK(expr) Check((expr), #expr, __FILE__, __LINE__)

void WriteFile(const std::filesystem::path& path, const std::string& contents) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << contents;
}

void TestStrings() {
    CHECK(uipbr::TrimAscii("  Hello \r\n") == "Hello");
    CHECK(uipbr::ToLowerAscii("HUD/Radar") == "hud/radar");
    CHECK(uipbr::IEqualsAscii("HUD", "hud"));
    CHECK(!uipbr::IEqualsAscii("HUD", "hud2"));
    CHECK(uipbr::NormalizeResourceName(" HUD\\RADAR ") == "hud\\radar");
    CHECK(uipbr::NormalizeResourceName("HUD/Radar") == "hud\\radar");
    CHECK(uipbr::JoinKey("HUD", "radar") == "HUD\x1fradar");
}

void TestIni() {
    uipbr::IniFile ini;
    const bool loaded = ini.LoadFromString(
        "\xEF\xBB\xBF[General]\n"
        "Enabled = 1 ; inline comment\n"
        "Name = \"hello world\"\n"
        "BadLine\n"
        "[Cubemap]\n"
        "Resolution=256\n",
        "test.ini");
    CHECK(loaded);
    CHECK(ini.GetBool("general", "ENABLED", false));
    CHECK(ini.GetString("General", "Name", "") == "hello world");
    CHECK(ini.GetInt("Cubemap", "Resolution", 0, 1, 1000) == 256);
    CHECK(!ini.GetBool("General", "Missing", false));
    CHECK(!ini.Warnings().empty());
    CHECK(ini.HasSection("general"));
    CHECK(ini.HasKey("General", "name"));
}

void TestConfig() {
    const auto temp = std::filesystem::temp_directory_path() / "uipbr_test_config";
    std::error_code ec;
    std::filesystem::remove_all(temp, ec);
    std::filesystem::create_directories(temp / "UIShaders", ec);
    WriteFile(temp / "UIShaders" / "config.ini",
              "[General]\nEnabled=0\n"
              "[Cubemap]\nEnableReflectionCapture=1\nResolution=100\nCaptureDistance=99\n"
              "[UI]\nMonitorD3D9=0\nApplyDirect3D=0\nApplyDirectVertexBuffer=1\n"
              "RequireBackbufferForDirect=1\n"
              "UseDefaultMaterial=1\nUseDefaultMaterialIm2D=1\n"
              "MonitorHookMask=0x1FFFFF\nMinConfidence=77\n"
              "Log=1\nLogConfirmed=1\n"
              "LogProbable=0\nLogTextures=1\nContentHash=0\nMaxHashResolution=512\n"
              "MaxIdentities=1024\n"
              "[Lighting]\nMaxPointLights=99\nMaxVehicleLights=9\nMaxSearchlights=9\n"
              "MaxSunDirectionalLights=9\nEnableSunDirectionalLights=0\nEnableAmbientLight=0\n"
              "PointLightsIntensityMultiplier=150.0\nAmbientIntensityMultiplier=120.0\n"
              "VehicleLightsIntensityMultiplier=300.0\n"
              "SunDirectionalLightsIntensityMultiplier=1000.0\n"
              "SearchlightsIntensityMultiplier=2000.0\n"
              "[Debug]\nViewMode=GlassLightSpecular\n")
        ;

    const auto config = uipbr::AppConfig::Load(temp);
    CHECK(!config.general.enabled);
    CHECK(config.cubemap.enableReflectionCapture);
    CHECK(config.cubemap.resolution == 128);
    CHECK(std::fabs(config.cubemap.captureDistance - 10.0f) < 0.0001f);
    CHECK(config.lighting.maxPointLights == 8);
    CHECK(config.lighting.maxVehicleLights == 4);
    CHECK(config.lighting.maxSearchlights == 4);
    CHECK(config.lighting.maxSunDirectionalLights == 4);
    CHECK(!config.lighting.enableSunDirectionalLights);
    CHECK(!config.lighting.enableAmbientLight);
    CHECK(std::fabs(config.lighting.pointLightsIntensityMultiplier - 150.0f) < 0.0001f);
    CHECK(std::fabs(config.lighting.ambientIntensity - 120.0f) < 0.0001f);
    CHECK(std::fabs(config.lighting.vehicleLightsIntensity - 300.0f) < 0.0001f);
    CHECK(std::fabs(config.lighting.sunDirectionalLightsIntensity - 1000.0f) < 0.0001f);
    CHECK(std::fabs(config.lighting.searchlightsIntensity - 2000.0f) < 0.0001f);
    CHECK(config.general.debugViewMode == uipbr::DebugViewMode::GlassLightSpecular);
    CHECK(!config.ui.monitorD3D9);
    CHECK(!config.ui.applyDirect3D);
    CHECK(config.ui.applyDirectVertexBuffer);
    CHECK(config.ui.requireBackbufferForDirect);
    CHECK(config.ui.useDefaultMaterial);
    CHECK(config.ui.useDefaultMaterialIm2D);
    CHECK(config.ui.monitorHookMask == 0x1FFFFFu);
    CHECK(config.ui.minConfidence == 77);
    CHECK(config.ui.log);
    CHECK(config.ui.logProbable == false);
    CHECK(config.ui.logTextures);
    CHECK(!config.ui.contentHash);
    CHECK(config.ui.maxHashResolution == 512);
    CHECK(config.ui.maxIdentities == 1024);
    CHECK(!config.warnings.empty());

    const auto defaultPath = temp / "UIShaders" / "default.ini";
    CHECK(uipbr::AppConfig::WriteDefault(defaultPath));
    CHECK(std::filesystem::exists(defaultPath));
    std::filesystem::remove_all(temp, ec);
}

void TestMaterialCatalog() {
    const auto temp = std::filesystem::temp_directory_path() / "uipbr_test_materials";
    std::error_code ec;
    std::filesystem::remove_all(temp, ec);
    std::filesystem::create_directories(temp / "HUD" / "radar", ec);
    std::filesystem::create_directories(temp / "HUD" / "glassdisabled", ec);
    std::filesystem::create_directories(temp / "Rules" / "blocked", ec);
    WriteFile(temp / "Rules" / "blocked" / "material.ini",
              "[Identity]\nSourcePath=blocked/asset.dds\nExclude=1\n");
    WriteFile(temp / "HUD" / "glassdisabled" / "glass.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "glassdisabled" / "glassmaterial.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "glassdisabled" / "glassnormal.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "glassdisabled" / "material.ini",
              "[Material]\nEnablePBR=0\n[Glass]\nEnabled=0\n");
    WriteFile(temp / "HUD" / "radar" / "normal.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "roughness.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "rimlight.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "rim_sdf.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "cubemap.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "glasscubemap.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "glassrefraction.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "refraction_mask.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "glass.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "glassmaterial.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "glassnormal.png", "not-a-real-png");
    WriteFile(temp / "HUD" / "radar" / "material.ini",
              "[BasePBRMaterial]\nEnableBasePBR=1\nMetallicMultiplier=2.0\n"
              "RoughnessMultiplier=1.4\nAOMultiplier=0.9\nNormalStrengthMultiplier=1.5\n"
              "ReflectionEnabled=0\nEnableCubemapReflection=1\n"
              "ReflectionIntensityMultiplier=1.5\nBrightnessMultiplier=16.0\n"
              "[RimLight]\nEnabled=1\nNormalRim=1\nDirectionalRim=1\n"
              "SunlightRimlight=1\n"
              "Exponent=2.5\nIntensity=0.8\n"
              "MinWidth=2.0\nMaxWidth=6.0\nWidthCurve=3.0\n"
              "MinIntensity=0.1\nMaxIntensity=1.1\nIntensityCurve=1.5\n"
              "MinSaturation=0.3\nMaxSaturation=10.0\nSaturationCurve=2.5\n"
              "SDFRange=20.0\n"
              "[Reflection]\nEnabled=1\n"
              "[Bloom]\nEnabled=1\nRadius=6.5\nMinIntensity=0.2\nMaxIntensity=2.3\n"
              "IntensityCurve=1.7\nMinSaturation=0.35\nMaxSaturation=100.0\nSaturationCurve=1.9\n"
              "[Refraction]\nRefractionEnabled=1\nRefractionMultiplier=1.25\n"
              "[GlassPBRMaterial]\nEnabled=1\nEnableEnvironmentReflection=1\n"
              "EnableCubemapReflection=0\n"
              "NormalStrengthMultiplier=1.75\nRefractionStrengthMultiplier=2.0\n"
              "ReflectionIntensityMultiplier=0.7\n"
              "RefractUI=1\nMetallicMultiplier=1.2\nRoughnessMultiplier=0.8\n"
              "AOMultiplier=0.6\nBrightnessMultiplier=3.0\nBaseColorMultiplier=1.1\n"
              "SpecularAAStrength=1.5\n"
              "[Identity]\nSourcePath=custom_hud\\health_bar.dds;path/alias.png\n"
              "SourcePathPrefix=hud/prefix_root/\n"
              "ContentHash=0123456789ABCDEF\nPriority=25\n");

    uipbr::MaterialCatalog catalog;
    std::vector<std::string> warnings;
    CHECK(catalog.Scan(temp, 128, 256, warnings));
    CHECK(catalog.Stats().materials == 3);
    CHECK(catalog.Stats().txdFolders == 2);
    CHECK(catalog.Stats().textureFolders == 3);

    const auto* material = catalog.Find("hud", "RADAR");
    CHECK(material != nullptr);
    if (material) {
        CHECK(material->txdName == "HUD");
        CHECK(material->textureName == "radar");
        CHECK(material->hasNormal);
        CHECK(material->hasRoughness);
        CHECK(material->hasRimLightMask);
        CHECK(material->hasRimSdf);
        CHECK(material->hasFixedCubemap);
        CHECK(material->reflectionEnabled);
        CHECK(std::fabs(material->rimSdfRange - 20.0f) < 0.0001f);
        CHECK(material->bloomEnabled);
        CHECK(std::fabs(material->bloomRadius - 6.5f) < 0.0001f);
        CHECK(std::fabs(material->bloomMinIntensity - 0.2f) < 0.0001f);
        CHECK(std::fabs(material->bloomMaxIntensity - 2.3f) < 0.0001f);
        CHECK(std::fabs(material->bloomIntensityCurve - 1.7f) < 0.0001f);
        CHECK(std::fabs(material->bloomMinSaturation - 0.35f) < 0.0001f);
        CHECK(std::fabs(material->bloomMaxSaturation - 100.0f) < 0.0001f);
        CHECK(std::fabs(material->bloomSaturationCurve - 1.9f) < 0.0001f);
        CHECK(material->hasRefractionNormal);
        CHECK(material->hasDedicatedRefractionNormal);
        CHECK(material->hasSeparateRefractionMask);
        CHECK(material->refractionEnabled);
        CHECK(std::fabs(material->refractionStrength - 2.0f) < 0.0001f);
        CHECK(material->pbrEnabled);
        CHECK(material->rimEnabled);
        CHECK(material->sunlightRimlight);
        CHECK(std::fabs(material->rimExponent - 2.5f) < 0.0001f);
        CHECK(material->cubemapReflectionEnabled);
        CHECK(std::fabs(material->reflectionIntensity - 1.5f) < 0.0001f);
        CHECK(std::fabs(material->brightnessMultiplier - 16.0f) < 0.0001f);
        CHECK(std::fabs(material->glassReflectionIntensity - 0.7f) < 0.0001f);
        CHECK(material->glassReflectionEnabled);
        CHECK(!material->glassCubemapReflectionEnabled);
        CHECK(std::fabs(material->glassMetallicMultiplier - 1.2f) < 0.0001f);
        CHECK(std::fabs(material->glassRoughnessMultiplier - 0.8f) < 0.0001f);
        CHECK(std::fabs(material->glassAOMultiplier - 0.6f) < 0.0001f);
        CHECK(std::fabs(material->glassBrightnessMultiplier - 3.0f) < 0.0001f);
        CHECK(std::fabs(material->glassBaseColorMultiplier - 1.1f) < 0.0001f);
        CHECK(std::fabs(material->glassSpecularAAStrength - 1.5f) < 0.0001f);
        CHECK(material->glassRefractUI);
        CHECK(material->hasGlassColor);
        CHECK(material->hasGlassMaterial);
        CHECK(material->hasGlassNormal);
        CHECK(material->hasGlassFixedCubemap);
        CHECK(material->glassAvailable);
        CHECK(material->glassEnabled);
        CHECK(std::fabs(material->glassNormalStrength - 1.75f) < 0.0001f);
        CHECK(material->rimLight);
        CHECK(material->directionalRimLight);
        CHECK(std::fabs(material->rimIntensity - 0.8f) < 0.0001f);
        CHECK(std::fabs(material->directionalMinWidth - 2.0f) < 0.0001f);
        CHECK(std::fabs(material->directionalMaxWidth - 6.0f) < 0.0001f);
        CHECK(std::fabs(material->directionalWidthCurve - 3.0f) < 0.0001f);
        CHECK(std::fabs(material->directionalMinIntensity - 0.1f) < 0.0001f);
        CHECK(std::fabs(material->directionalMaxIntensity - 1.1f) < 0.0001f);
        CHECK(std::fabs(material->directionalIntensityCurve - 1.5f) < 0.0001f);
        CHECK(std::fabs(material->directionalMinSaturation - 0.3f) < 0.0001f);
        CHECK(std::fabs(material->directionalMaxSaturation - 10.0f) < 0.0001f);
        CHECK(std::fabs(material->directionalSaturationCurve - 2.5f) < 0.0001f);
        CHECK(!material->hasMetallic);
        CHECK(std::fabs(material->metallicMultiplier - 2.0f) < 0.0001f);
        CHECK(std::fabs(material->roughnessMultiplier - 1.4f) < 0.0001f);
        CHECK(std::fabs(material->aoMultiplier - 0.9f) < 0.0001f);
        CHECK(std::fabs(material->normalStrength - 1.5f) < 0.0001f);
        CHECK(material->identitySourcePaths.size() == 2);
        CHECK(material->identitySourcePathPrefixes.size() == 1);
        CHECK(material->identityContentHashes.size() == 1);
        CHECK(material->identityPriority == 25);
    }

    uipbr::TextureIdentity byPath;
    byPath.sourcePath = "CUSTOM_HUD/HEALTH_BAR.DDS";
    uipbr::MaterialCatalog::IdentityMatch match;
    CHECK(catalog.FindByIdentity(byPath, &match) == material);
    CHECK(match.keyType == "path");
    uipbr::TextureIdentity byHash;
    byHash.contentHash = 0x0123456789ABCDEFull;
    CHECK(catalog.FindByIdentity(byHash, &match) == material);
    CHECK(match.keyType == "chash");
    uipbr::TextureIdentity byPrefix;
    byPrefix.sourcePath = "HUD/prefix_root/icon.dds";
    CHECK(catalog.FindByIdentity(byPrefix, &match) == material);
    CHECK(match.keyType == "prefix");
    uipbr::TextureIdentity blocked;
    blocked.sourcePath = "BLOCKED/ASSET.DDS";
    CHECK(catalog.FindByIdentity(blocked, &match) == nullptr);
    CHECK(match.excluded);
    CHECK(catalog.DefaultMaterial().pbrEnabled);
    CHECK(catalog.DefaultMaterial().identityKey == "__default__");
    CHECK(!catalog.DefaultMaterial().reflectionEnabled);
    const auto* disabledGlass = catalog.Find("HUD", "glassdisabled");
    CHECK(disabledGlass != nullptr);
    if (disabledGlass) {
        CHECK(disabledGlass->glassAvailable);
        CHECK(!disabledGlass->glassEnabled);
        CHECK(!disabledGlass->pbrEnabled);
    }
    CHECK(catalog.Find("HUD", "missing") == nullptr);

    std::filesystem::create_directories(temp / "GLOW" / "icon", ec);
    WriteFile(temp / "GLOW" / "icon" / "glowmap.png", "not-a-real-png");
    WriteFile(temp / "GLOW" / "icon" / "material.ini",
              "[Material]\nEnablePBR=1\n"
              "[Glow]\nEnabled=1\nMultiplier=2.5\nExposure=1.25\nToneMappingExposure=0.75\n"
              "StartTime=19\nFullTime=20\nFadeStartTime=5\nEndTime=6\n");
    uipbr::MaterialCatalog glowCatalog;
    std::vector<std::string> glowWarnings;
    CHECK(glowCatalog.Scan(temp, 128, 256, glowWarnings));
    const auto* glowMaterial = glowCatalog.Find("GLOW", "icon");
    CHECK(glowMaterial != nullptr);
    if (glowMaterial) {
        CHECK(glowMaterial->hasGlowMap);
        CHECK(glowMaterial->glowEnabled);
        CHECK(glowMaterial->glowTimeEnabled);
        CHECK(std::fabs(glowMaterial->glowMultiplier - 2.5f) < 0.0001f);
        CHECK(std::fabs(glowMaterial->glowExposure - 1.25f) < 0.0001f);
        CHECK(std::fabs(glowMaterial->glowToneMappingExposure - 0.75f) < 0.0001f);
        CHECK(std::fabs(glowMaterial->glowStartTime - 19.0f) < 0.0001f);
        CHECK(std::fabs(glowMaterial->glowFullTime - 20.0f) < 0.0001f);
        CHECK(std::fabs(glowMaterial->glowFadeStartTime - 5.0f) < 0.0001f);
        CHECK(std::fabs(glowMaterial->glowEndTime - 6.0f) < 0.0001f);
    }

    std::filesystem::create_directories(temp / "GLASSREFRA" / "icon", ec);
    WriteFile(temp / "GLASSREFRA" / "icon" / "refraction_normal.png", "not-a-real-png");
    WriteFile(temp / "GLASSREFRA" / "icon" / "material.ini", "[Glass]\nEnabled=0\n");
    uipbr::MaterialCatalog glassRefractionCatalog;
    std::vector<std::string> glassRefractionWarnings;
    CHECK(glassRefractionCatalog.Scan(temp, 128, 256, glassRefractionWarnings));
    const auto* glassRefraction = glassRefractionCatalog.Find("GLASSREFRA", "icon");
    CHECK(glassRefraction != nullptr);
    if (glassRefraction) {
        CHECK(glassRefraction->glassExplicit);
        CHECK(!glassRefraction->glassEnabled);
        CHECK(!glassRefraction->refractionExplicit);
        CHECK(!glassRefraction->refractionEnabled);
    }

    std::filesystem::create_directories(temp / "GLASSREFRAON" / "icon", ec);
    WriteFile(temp / "GLASSREFRAON" / "icon" / "refraction_normal.png", "not-a-real-png");
    WriteFile(temp / "GLASSREFRAON" / "icon" / "material.ini",
              "[Glass]\nEnabled=0\n[Refraction]\nRefractionEnabled=1\n");
    uipbr::MaterialCatalog glassRefractionOverrideCatalog;
    std::vector<std::string> glassRefractionOverrideWarnings;
    CHECK(glassRefractionOverrideCatalog.Scan(temp, 128, 256,
                                              glassRefractionOverrideWarnings));
    const auto* glassRefractionOverride =
        glassRefractionOverrideCatalog.Find("GLASSREFRAON", "icon");
    CHECK(glassRefractionOverride != nullptr);
    if (glassRefractionOverride) {
        CHECK(glassRefractionOverride->glassExplicit);
        CHECK(!glassRefractionOverride->glassEnabled);
        CHECK(glassRefractionOverride->refractionExplicit);
        CHECK(glassRefractionOverride->refractionEnabled);
    }

    std::filesystem::create_directories(temp / "GLOWMISSING" / "icon", ec);
    WriteFile(temp / "GLOWMISSING" / "icon" / "material.ini",
              "[Material]\nEnablePBR=1\n[Glow]\nEnabled=1\n");
    uipbr::MaterialCatalog missingGlowCatalog;
    std::vector<std::string> missingGlowWarnings;
    CHECK(missingGlowCatalog.Scan(temp, 128, 256, missingGlowWarnings));
    const auto* missingGlow = missingGlowCatalog.Find("GLOWMISSING", "icon");
    CHECK(missingGlow != nullptr);
    if (missingGlow) {
        CHECK(!missingGlow->hasGlowMap);
        CHECK(!missingGlow->glowEnabled);
    }
    bool missingGlowWarning = false;
    for (const auto& warning : missingGlowWarnings) {
        if (warning.find("glowmap.png is missing") != std::string::npos) {
            missingGlowWarning = true;
        }
    }
    CHECK(missingGlowWarning);

    std::filesystem::remove_all(temp, ec);
}

void TestGlowTimeline() {
    // 19:00 -> 20:00 ramp up, 20:00 -> 05:00 full, 05:00 -> 06:00 fade out.
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(18.0f, 19.0f, 20.0f, 5.0f, 6.0f)) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(19.0f, 19.0f, 20.0f, 5.0f, 6.0f)) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(19.5f, 19.0f, 20.0f, 5.0f, 6.0f) - 0.5f) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(20.0f, 19.0f, 20.0f, 5.0f, 6.0f) - 1.0f) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(0.0f, 19.0f, 20.0f, 5.0f, 6.0f) - 1.0f) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(5.0f, 19.0f, 20.0f, 5.0f, 6.0f) - 1.0f) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(5.5f, 19.0f, 20.0f, 5.0f, 6.0f) - 0.5f) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(6.0f, 19.0f, 20.0f, 5.0f, 6.0f)) <
          0.0001f);
    CHECK(std::fabs(uipbr::EvaluateGlowTimeFactor(7.0f, 19.0f, 20.0f, 5.0f, 6.0f)) <
          0.0001f);
}

void TestLightSelection() {
    std::vector<uipbr::LightCandidate> lights;
    for (int i = 0; i < 12; ++i) {
        uipbr::LightCandidate light;
        light.kind = uipbr::LightKind::Point;
        light.position = {static_cast<float>(i) * 0.1f, 0.0f, 0.0f};
        light.range = 100.0f;
        light.intensity = static_cast<float>(i + 1);
        lights.push_back(light);
    }
    const uipbr::LightBounds bounds{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
    uipbr::LightFrame frame;
    frame.sunIntensity = 0.5f;
    frame.ambient = {0.25f, 0.5f, 0.75f};
    uipbr::LightDebugStats stats;
    uipbr::LightSelector::Select(lights, bounds, 8, 4, 2, 2, frame, &stats);
    CHECK(frame.pointCount == 8);
    CHECK(frame.spotCount == 0);
    CHECK(frame.sunIntensity == 0.5f);
    CHECK(frame.ambient.z == 0.75f);
    CHECK(frame.points[0].intensity == 12.0f); // selection must not apply attenuation
    CHECK(frame.points[7].intensity >= 1.0f);

    std::vector<uipbr::LightCandidate> spots;
    for (int i = 0; i < 6; ++i) {
        uipbr::LightCandidate light;
        light.kind = i < 4 ? uipbr::LightKind::VehicleHeadlight
                           : uipbr::LightKind::Searchlight;
        light.position = {0.0f, 0.0f, 1.0f};
        light.direction = {0.0f, 0.0f, -1.0f};
        light.range = 10.0f;
        light.intensity = 1.0f;
        light.cosInner = 0.9f;
        light.cosOuter = 0.7f;
        light.hasDirection = true;
        spots.push_back(light);
    }
    uipbr::LightSelector::Select(spots, bounds, 8, 4, 2, 2, frame, &stats);
    CHECK(frame.pointCount == 0);
    CHECK(frame.spotCount == 6);
    CHECK(frame.vehicleCount == 4);
    CHECK(frame.searchlightCount == 2);
    CHECK(frame.sunDirectionalCount == 0);

    std::vector<uipbr::LightCandidate> directional;
    for (int i = 0; i < 5; ++i) {
        uipbr::LightCandidate light;
        light.kind = uipbr::LightKind::SunDirectional;
        light.position = {0.0f, 0.0f, 1.0f};
        light.direction = {0.0f, 0.0f, -1.0f};
        light.range = 10.0f;
        light.intensity = 1.0f;
        light.hasDirection = true;
        directional.push_back(light);
    }
    uipbr::LightSelector::Select(directional, bounds, 8, 4, 4, 3, frame, &stats);
    CHECK(frame.pointCount == 0);
    CHECK(frame.vehicleCount == 0);
    CHECK(frame.searchlightCount == 0);
    CHECK(frame.sunDirectionalCount == 3);
    CHECK(frame.spotCount == 3);
}

void TestSH() {
    const uipbr::SH9 ambient = uipbr::SH9::FromAmbient({0.5f, 0.4f, 0.3f});
    const auto irradiance = ambient.EvaluateIrradiance({0.0f, 1.0f, 0.0f});
    CHECK(std::fabs(irradiance.x - 0.5f) < 0.02f);
    CHECK(std::fabs(irradiance.y - 0.4f) < 0.02f);
    CHECK(std::fabs(irradiance.z - 0.3f) < 0.02f);

    std::array<double, 27> accum{};
    uipbr::AccumulateSH9({0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, accum);
    const auto sh = uipbr::FinalizeSH9(accum, 1);
    const auto value = sh.EvaluateIrradiance({0.0f, 1.0f, 0.0f});
    CHECK(value.x > 0.0f);

    // A constant-colour cube must evaluate back to that constant colour.
    constexpr int size = 8;
    std::vector<float> faceValues(static_cast<std::size_t>(size) * size * 3u);
    for (std::size_t i = 0; i < faceValues.size(); i += 3) {
        faceValues[i + 0] = 0.25f;
        faceValues[i + 1] = 0.5f;
        faceValues[i + 2] = 0.75f;
    }
    const float* faces[6]{};
    const float* facePtr = faceValues.data();
    for (int i = 0; i < 6; ++i) {
        faces[i] = facePtr;
    }
    const std::array<uipbr::Vec3, 6> right{{{0, 0, -1}, {0, 0, 1}, {1, 0, 0},
                                            {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}}};
    const std::array<uipbr::Vec3, 6> up{{{0, 1, 0}, {0, 1, 0}, {0, 0, -1},
                                         {0, 0, 1}, {0, 1, 0}, {0, 1, 0}}};
    const std::array<uipbr::Vec3, 6> forward{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0},
                                              {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    const auto cubeSH =
        uipbr::SH9::FromCubeFaces(faces, size, right.data(), up.data(), forward.data());
    const auto cubeValue = cubeSH.EvaluateIrradiance({0.0f, 0.0f, 1.0f});
    CHECK(std::fabs(cubeValue.x - 0.25f) < 0.02f);
    CHECK(std::fabs(cubeValue.y - 0.50f) < 0.02f);
    CHECK(std::fabs(cubeValue.z - 0.75f) < 0.02f);
}

void TestUiIndices() {
    std::vector<std::uint16_t> out;
    const std::uint16_t indices16[] = {2, 3, 5};
    CHECK(uipbr::NormalizeUiIndices(indices16, false, 3, 2, 4, out));
    CHECK(out.size() == 3);
    CHECK(out[0] == 0 && out[1] == 1 && out[2] == 3);

    const std::uint16_t bad16[] = {2, 6, 3};
    CHECK(!uipbr::NormalizeUiIndices(bad16, false, 3, 2, 4, out));

    const std::uint32_t indices32[] = {10, 11, 12};
    CHECK(uipbr::NormalizeUiIndices(indices32, true, 3, 10, 3, out));
    CHECK(out.size() == 3);
    CHECK(out[0] == 0 && out[1] == 1 && out[2] == 2);

    const std::uint32_t tooLarge[] = {70000};
    CHECK(!uipbr::NormalizeUiIndices(tooLarge, true, 1, 0, 70001, out));

    CHECK(uipbr::UiPrimitiveIndexCount(D3DPT_TRIANGLELIST, 4) == 12);
    CHECK(uipbr::UiPrimitiveIndexCount(D3DPT_TRIANGLESTRIP, 4) == 6);
    CHECK(uipbr::UiPrimitiveIndexCount(D3DPT_TRIANGLEFAN, 4) == 6);
    const std::vector<std::uint16_t> strip = {0, 1, 2, 3};
    std::vector<std::uint16_t> expanded;
    CHECK(uipbr::ExpandUiTriangles(strip, D3DPT_TRIANGLESTRIP, expanded));
    CHECK(expanded.size() == 6);
    CHECK(expanded[0] == 0 && expanded[1] == 1 && expanded[2] == 2);
    CHECK(expanded[3] == 2 && expanded[4] == 1 && expanded[5] == 3);
    const std::vector<std::uint16_t> fan = {0, 1, 2, 3};
    CHECK(uipbr::ExpandUiTriangles(fan, D3DPT_TRIANGLEFAN, expanded));
    CHECK(expanded.size() == 6);
    CHECK(expanded[0] == 0 && expanded[1] == 1 && expanded[2] == 2);
    CHECK(expanded[3] == 0 && expanded[4] == 2 && expanded[5] == 3);
}

} // namespace

int main() {
    TestStrings();
    TestIni();
    TestConfig();
    TestMaterialCatalog();
    TestGlowTimeline();
    TestLightSelection();
    TestSH();
    TestUiIndices();

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All UIShaders unit tests passed\n";
    return 0;
}
