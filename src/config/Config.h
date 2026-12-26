#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace uipbr {

enum class DebugViewMode {
    Full = 0,
    BaseColor = 1,
    Normal = 2,
    Reflection = 4,
    AmbientLight = 5,
    PBRLight = 6,
    PBRLightDiffuse = 7,
    Rim = 8,
    DirectionalRim = 9,
    Refraction = 10,
    EdgeNormal = 11,
    Facing = 12,
    RimWidth = 13,
    EdgeDistance = 14,
    RimBand = 15,
    RimMask = 16,
    Bloom = 18,
    CubeRaw = 20,
    ReflectionDir = 21,
    RayDir = 22,
    BaseNormal = 23,
    GlassColor = 26,
    GlassOpacity = 27,
    GlassRoughness = 28,
    GlassMetallic = 29,
    GlassSpecularMask = 30,
    GlassNormal = 31,
    GlassLight = 32,
    GlassLightDiffuse = 33,
    GlassLightSpecular = 34,
    GlassReflection = 36,
    PBRLightSpecular = 39,
    PBRRoughness = 40,
    PBRMetallic = 41,
    PBRRoughnessRaw = 42,
    PBRRoughnessFiltered = 43,
    PBRRoughnessAA = 44,
    PBRRoughnessVariance = 45,
    PBRLightSpecularBeforeAA = 46,
    PBRLightSpecularAfterAA = 47,
    GlassAmbientLight = 48,
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct GeneralConfig {
    bool enabled = true;
    bool debugMode = false;
    DebugViewMode debugViewMode = DebugViewMode::Full;
};

struct CubemapConfig {
    // Global realtime skygfx-style reflection capture master switch.
    bool enableReflectionCapture = false;
    // skygfx Env vehicle pipeline uses one square 2D sphere-map render target.
    int resolution = 256;
    // skygfx envMapFarClipMult: reflection sphere radius is 60 * CaptureDistance.
    float captureDistance = 1.0f;
};

struct LightingConfig {
    int maxPointLights = 8;
    int maxVehicleLights = 4;
    int maxSearchlights = 2;
    int maxSunDirectionalLights = 4;
    bool enablePointLights = true;
    bool enableVehicleLights = true;
    bool enableSearchlights = true;
    bool enableSunDirectionalLights = true;
    bool enableAmbientLight = true;
    float pointLightsIntensityMultiplier = 1.0f;
    float ambientIntensity = 1.0f;
    float vehicleLightsIntensity = 1.0f;
    float sunDirectionalLightsIntensity = 1.0f;
    float vehicleSpotInnerDegrees = 15.0f;
    float vehicleSpotOuterDegrees = 32.0f;
    float searchlightsIntensity = 1.0f;
    Vec3 searchlightColor{1.0f, 0.97f, 0.88f};
    float gamma = 2.2f;
};

struct VirtualSurfaceConfig {
    float distance = 5.0f;
    bool useCameraFacingPlane = true;
};

struct PerformanceConfig {
    int maxMaterialCount = 128;
    int maxTextureCache = 256;
    bool enableShaderCache = true;
};

struct UiConfig {
    // Default-off is intentional: this build prioritizes game rendering
    // stability. Enable the monitor only for controlled diagnostics.
    bool monitorD3D9 = false;
    bool textureIdentity = true;
    bool applyDirect3D = false;
    bool applyDirectVertexBuffer = false;
    bool requireBackbufferForDirect = false;
    bool useDefaultMaterial = false;
    bool useDefaultMaterialIm2D = false;
    // Bitmask of D3D9 monitor hooks. Default 0: enabling MonitorD3D9 alone does
    // not touch d3d9.dll until specific hooks are selected for diagnosis.
    std::uint32_t monitorHookMask = 0;
    int minConfidence = 55;
    bool log = false;
    bool logConfirmed = true;
    bool logProbable = true;
    bool logUnknown = false;
    bool logNonUi = false;
    bool logTextures = false;
    bool logMaterials = false;
    int maxLogsPerSecond = 4;
    bool contentHash = false;
    int maxHashResolution = 1024;
    int maxIdentities = 4096;
};

struct AppConfig {
    GeneralConfig general;
    CubemapConfig cubemap;
    LightingConfig lighting;
    VirtualSurfaceConfig virtualSurface;
    PerformanceConfig performance;
    UiConfig ui;

    std::filesystem::path rootDirectory;
    std::filesystem::path configPath;
    std::filesystem::path materialsDirectory;
    std::filesystem::path shaderPath;
    std::filesystem::path logPath;

    std::vector<std::string> warnings;

    static AppConfig Load(const std::filesystem::path& gameDirectory);
    static bool WriteDefault(const std::filesystem::path& path);
};

const char* ToString(DebugViewMode mode);

} // namespace uipbr
