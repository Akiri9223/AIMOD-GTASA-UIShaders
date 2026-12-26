#pragma once

#include "config/Config.h"

#include <array>
#include <vector>

namespace uipbr {

constexpr int kMaxPointLights = 8;
constexpr int kMaxVehicleLights = 4;
constexpr int kMaxSearchlights = 4;
constexpr int kMaxSunDirectionalLights = 4;
constexpr int kMaxSpotLights =
    kMaxVehicleLights + kMaxSearchlights + kMaxSunDirectionalLights;

// The distinction is made from the actual CPointLight type, entity and
// direction/colour. It is kept for debug statistics and budget selection; the
// pixel shader consumes the unified point/spot arrays.
enum class LightKind {
    Point,
    VehicleHeadlight,
    VehicleTaillight,
    SunDirectional,
    Searchlight,
    Sun,
};

struct LightCandidate {
    LightKind kind = LightKind::Point;
    int sourceType = -1;
    bool sourceVehicle = false;
    Vec3 position{};
    Vec3 direction{}; // light -> target, normalized when valid
    Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float cosInner = 1.0f;
    float cosOuter = 0.0f;
    bool hasDirection = false;
};

struct PointLightData {
    Vec3 position{};
    float range = 1.0f;
    Vec3 color{};
    float intensity = 1.0f;
};

struct SpotLightData {
    Vec3 position{};
    float range = 1.0f;
    Vec3 direction{};
    float cosOuter = 0.0f;
    Vec3 color{};
    float intensity = 1.0f;
    float cosInner = 1.0f;
};

struct LightBounds {
    Vec3 min{};
    Vec3 max{};
};

struct LightDebugStats {
    unsigned int registered = 0;
    unsigned int rawPoint = 0;
    unsigned int rawSpot = 0;
    unsigned int rawDark = 0;
    unsigned int rawVehicle = 0;

    unsigned int identifiedPoint = 0;
    unsigned int identifiedVehicleHeadlight = 0;
    unsigned int identifiedVehicleTaillight = 0;
    unsigned int identifiedSunDirectional = 0;
    unsigned int identifiedSearchlight = 0;
    unsigned int identifiedSun = 0;
    unsigned int candidates = 0;

    unsigned int selectedPoints = 0;
    unsigned int selectedVehicles = 0;
    unsigned int selectedSearchlights = 0;
    unsigned int selectedSunDirectionals = 0;

    unsigned int droppedDisabled = 0;
    unsigned int droppedDark = 0;
    unsigned int droppedZeroColor = 0;
    unsigned int droppedInvalid = 0;
    unsigned int droppedOutOfRange = 0;
    unsigned int droppedBudget = 0;
};

struct LightFrame {
    std::array<PointLightData, kMaxPointLights> points{};
    int pointCount = 0;

    std::array<SpotLightData, kMaxSpotLights> spots{};
    int spotCount = 0;
    // Spots are stored in category order: vehicles, searchlights, sun-directionals.
    int vehicleCount = 0;
    int searchlightCount = 0;
    int sunDirectionalCount = 0;

    Vec3 sunDirection{0.0f, 0.0f, 1.0f}; // direction from surface toward the sun
    Vec3 sunColor{};
    float sunIntensity = 0.0f;

    Vec3 ambient{};
    float ambientIntensity = 1.0f;
    bool ambientEnabled = true;
};

const char* ToString(LightKind kind);

class LightSelector {
public:
    static float Rank(const LightCandidate& light, const LightBounds& bounds);

    // The selection pass only does range screening and priority ordering. It
    // never applies the final distance attenuation; that is done per pixel in
    // the shader. sun/ambient fields in out are preserved.
    static void Select(const std::vector<LightCandidate>& candidates, const LightBounds& bounds,
                       int maxPointLights, int maxVehicleLights, int maxSearchlights,
                       int maxSunDirectionalLights, LightFrame& out, LightDebugStats* stats);
};

} // namespace uipbr
