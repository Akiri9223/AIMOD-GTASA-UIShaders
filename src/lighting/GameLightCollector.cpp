#include "lighting/GameLightCollector.h"

#include "common/Log.h"

#include <CPointLights.h>
#include <CPools.h>
#include <CTheScripts.h>
#include <CTimeCycle.h>
#include <CClock.h>
#include <CWeather.h>
#include <CEntity.h>
#include <CVehicle.h>
#include <CHeli.h>
#include <RenderWare.h>

#include <algorithm>
#include <cmath>

namespace uipbr {
namespace {

float Length(const Vec3& value) {
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}

Vec3 Normalize(const Vec3& value) {
    const float length = Length(value);
    if (length < 1e-6f) {
        return {};
    }
    return {value.x / length, value.y / length, value.z / length};
}

Vec3 ToVec3(const CVector& value) {
    return {value.x, value.y, value.z};
}

Vec3 ToVec3(const RwV3d& value) {
    return {value.x, value.y, value.z};
}

float MaxComponent(const Vec3& value) {
    return std::max(value.x, std::max(value.y, value.z));
}

Vec3 NormalizeColor(const Vec3& color, float maxComponent) {
    if (maxComponent <= 1e-5f) {
        return {};
    }
    return {color.x / maxComponent, color.y / maxComponent, color.z / maxComponent};
}

bool IsVehicleEntity(CEntity* entity) {
    return entity && IsEntityPointerValid(entity) && entity->m_nType == ENTITY_TYPE_VEHICLE;
}

bool IsRedDominant(const Vec3& color) {
    return color.x > 0.25f && color.x > color.y * 1.5f && color.x > color.z * 1.5f;
}

Vec3 VehicleForward(CEntity* entity) {
    if (!IsVehicleEntity(entity)) {
        return {};
    }
    return Normalize(ToVec3(entity->GetForward()));
}

bool IsHelicopterVehicle(const CVehicle* vehicle) {
    if (!vehicle) {
        return false;
    }
    return vehicle->m_nVehicleClass == VEHICLE_HELI ||
           vehicle->m_nVehicleClass == VEHICLE_FHELI;
}

std::vector<CVehicle*> GatherVehicles() {
    std::vector<CVehicle*> vehicles;
    CPool<CVehicle, CHeli>* pool = CPools::ms_pVehiclePool;
    if (!pool) {
        return vehicles;
    }
    vehicles.reserve(128);
    for (int i = 0; i < pool->m_nSize; ++i) {
        CVehicle* vehicle = pool->GetAt(i);
        if (vehicle && IsEntityPointerValid(vehicle)) {
            vehicles.push_back(vehicle);
        }
    }
    return vehicles;
}

// m_pEntityToLight is the entity *affected* by the CPointLight in SA, not a
// reliable source-vehicle pointer. Match the light position/direction against
// the live vehicle pool so player/ai headlights and taillights are not counted
// as generic directional lights.
CVehicle* FindVehicleLightSource(const CPointLight& light,
                                 const std::vector<CVehicle*>& vehicles,
                                 bool directional) {
    const Vec3 lightPosition = ToVec3(light.m_vecPosn);
    const Vec3 lightColor{light.m_fColorRed, light.m_fColorGreen, light.m_fColorBlue};
    CVehicle* best = nullptr;
    float bestDistanceSq = 36.0f; // 6 world units
    const Vec3 lightDirection = Normalize(ToVec3(light.m_vecDirection));
    const bool entityVehicle = IsVehicleEntity(light.m_pEntityToLight);
    if (!directional && !IsRedDominant(lightColor) && !entityVehicle) {
        // A plain white point light near a car is usually a street/other
        // point light, not a vehicle light. Only accept it when it is almost
        // exactly at the vehicle.
        bestDistanceSq = 2.25f;
    }

    if (entityVehicle) {
        auto* candidate = static_cast<CVehicle*>(light.m_pEntityToLight);
        const Vec3 candidatePosition = ToVec3(candidate->GetPosition());
        const float dx = candidatePosition.x - lightPosition.x;
        const float dy = candidatePosition.y - lightPosition.y;
        const float dz = candidatePosition.z - lightPosition.z;
        const float distanceSq = dx * dx + dy * dy + dz * dz;
        if (distanceSq <= 36.0f) {
            return candidate;
        }
    }

    for (CVehicle* vehicle : vehicles) {
        if (!vehicle) {
            continue;
        }
        const Vec3 vehiclePosition = ToVec3(vehicle->GetPosition());
        const float dx = vehiclePosition.x - lightPosition.x;
        const float dy = vehiclePosition.y - lightPosition.y;
        const float dz = vehiclePosition.z - lightPosition.z;
        const float distanceSq = dx * dx + dy * dy + dz * dz;
        if (distanceSq > bestDistanceSq) {
            continue;
        }

        if (directional) {
            const Vec3 forward = VehicleForward(vehicle);
            const float alignment = lightDirection.x * forward.x +
                                    lightDirection.y * forward.y +
                                    lightDirection.z * forward.z;
            // Headlights point forward; a white directional light near a
            // vehicle but pointing elsewhere is not a vehicle headlight.
            if (!IsRedDominant(lightColor) && alignment < 0.25f) {
                continue;
            }
        }

        if (distanceSq < bestDistanceSq) {
            bestDistanceSq = distanceSq;
            best = vehicle;
        }
    }
    return best;
}

LightBounds BuildInfinityBounds(const CameraFrame& camera, float virtualDistance) {
    const float distance = std::max(virtualDistance, 0.01f);
    const float halfWidth = std::max(0.01f, distance * camera.tanHalfFovX);
    const float halfHeight = std::max(0.01f, distance * camera.tanHalfFovY);
    const float halfDepth = std::max(0.01f, distance * 0.01f);

    const Vec3 center{camera.position.x + camera.forward.x * distance,
                      camera.position.y + camera.forward.y * distance,
                      camera.position.z + camera.forward.z * distance};

    LightBounds bounds{};
    bounds.min = {1e30f, 1e30f, 1e30f};
    bounds.max = {-1e30f, -1e30f, -1e30f};
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                const float fx = static_cast<float>(sx) * halfWidth;
                const float fy = static_cast<float>(sy) * halfHeight;
                const float fz = static_cast<float>(sz) * halfDepth;
                const Vec3 corner{
                    center.x + camera.right.x * fx + camera.up.x * fy + camera.forward.x * fz,
                    center.y + camera.right.y * fx + camera.up.y * fy + camera.forward.y * fz,
                    center.z + camera.right.z * fx + camera.up.z * fy + camera.forward.z * fz};
                bounds.min.x = std::min(bounds.min.x, corner.x);
                bounds.min.y = std::min(bounds.min.y, corner.y);
                bounds.min.z = std::min(bounds.min.z, corner.z);
                bounds.max.x = std::max(bounds.max.x, corner.x);
                bounds.max.y = std::max(bounds.max.y, corner.y);
                bounds.max.z = std::max(bounds.max.z, corner.z);
            }
        }
    }
    return bounds;
}

void LogCandidate(unsigned int index, const LightCandidate& light) {
    Log::Debug("light[%u] kind=%s type=%d vehicle=%d color=(%.3f,%.3f,%.3f) "
               "pos=(%.2f,%.2f,%.2f) dir=(%.3f,%.3f,%.3f) range=%.2f intensity=%.3f",
               index, ToString(light.kind), light.sourceType, light.sourceVehicle ? 1 : 0,
               light.color.x, light.color.y, light.color.z, light.position.x, light.position.y,
               light.position.z, light.direction.x, light.direction.y, light.direction.z,
               light.range, light.intensity);
}

} // namespace

const char* ToString(LightKind kind) {
    switch (kind) {
    case LightKind::VehicleHeadlight:
        return "VehicleHeadlight";
    case LightKind::VehicleTaillight:
        return "VehicleTaillight";
    case LightKind::SunDirectional:
        return "SunDirectional";
    case LightKind::Searchlight:
        return "Searchlight";
    case LightKind::Sun:
        return "Sun";
    case LightKind::Point:
    default:
        return "Point";
    }
}

void GameLightCollector::Collect(const CameraFrame& camera, float virtualDistance,
                                 const LightingConfig& config, LightFrame& out,
                                 LightDebugStats* stats, bool logDetails,
                                 const CPointLight* pointLights,
                                 unsigned int pointLightCount) const {
    out = {};
    out.ambientIntensity = config.ambientIntensity;

    LightDebugStats localStats{};
    LightDebugStats& debug = stats ? *stats : localStats;

    std::vector<LightCandidate> candidates;
    candidates.reserve(std::min<unsigned int>(CPointLights::NumLights, 32u) + 8u);

    if (config.enablePointLights || config.enableVehicleLights ||
        config.enableSunDirectionalLights) {
        CollectPointLights(config, candidates, debug, logDetails, pointLights, pointLightCount);
    }
    if (config.enableSearchlights) {
        CollectSearchlights(config, candidates, debug, logDetails);
    }
    CollectSun(config, out, debug);

    debug.candidates = static_cast<unsigned int>(candidates.size());
    if (logDetails) {
        for (unsigned int i = 0; i < candidates.size(); ++i) {
            LogCandidate(i, candidates[i]);
        }
    }

    const LightBounds bounds = BuildInfinityBounds(camera, virtualDistance);
    LightSelector::Select(candidates, bounds, config.maxPointLights, config.maxVehicleLights,
                          config.maxSearchlights, config.maxSunDirectionalLights, out,
                          &debug);
    out.ambientIntensity = config.ambientIntensity;

    if (logDetails) {
        for (int i = 0; i < out.pointCount; ++i) {
            const auto& light = out.points[static_cast<std::size_t>(i)];
            Log::Debug("selected point[%d] color=(%.3f,%.3f,%.3f) pos=(%.2f,%.2f,%.2f) "
                       "range=%.2f intensity=%.3f",
                       i, light.color.x, light.color.y, light.color.z, light.position.x,
                       light.position.y, light.position.z, light.range, light.intensity);
        }
        for (int i = 0; i < out.spotCount; ++i) {
            const auto& light = out.spots[static_cast<std::size_t>(i)];
            Log::Debug("selected spot[%d] color=(%.3f,%.3f,%.3f) pos=(%.2f,%.2f,%.2f) "
                       "dir=(%.3f,%.3f,%.3f) range=%.2f intensity=%.3f cos=%.3f/%.3f",
                       i, light.color.x, light.color.y, light.color.z, light.position.x,
                       light.position.y, light.position.z, light.direction.x, light.direction.y,
                       light.direction.z, light.range, light.intensity, light.cosInner,
                       light.cosOuter);
        }
    }
}

void GameLightCollector::CollectPointLights(const LightingConfig& config,
                                            std::vector<LightCandidate>& out,
                                            LightDebugStats& stats, bool logDetails,
                                            const CPointLight* pointLights,
                                            unsigned int pointLightCount) {
    const CPointLight* source = pointLights ? pointLights : CPointLights::aLights;
    const unsigned int available =
        pointLights ? pointLightCount : static_cast<unsigned int>(CPointLights::NumLights);
    const unsigned int count = source ? std::min<unsigned int>(available, 32u) : 0u;
    stats.registered = count;
    (void)logDetails;
    const std::vector<CVehicle*> vehicles = GatherVehicles();

    for (unsigned int i = 0; i < count; ++i) {
        const CPointLight& light = source[i];
        const int type = static_cast<int>(light.m_nType);
        if (type == 0) {
            ++stats.rawPoint;
        } else if (type == 1) {
            ++stats.rawSpot;
        } else if (type == 2) {
            ++stats.rawDark;
        }

        if (type == 2 || type < 0 || type > 2) {
            ++stats.droppedDark;
            continue;
        }

        const Vec3 color{light.m_fColorRed, light.m_fColorGreen, light.m_fColorBlue};
        const float maxColor = MaxComponent(color);
        if (maxColor <= 1e-5f) {
            ++stats.droppedZeroColor;
            continue;
        }
        const Vec3 normalizedColor = NormalizeColor(color, maxColor);
        const float range = std::max(light.m_fRange, 0.01f);

        CVehicle* vehicle = FindVehicleLightSource(light, vehicles, type == 1);
        const bool hasVehicle = vehicle != nullptr;
        if (hasVehicle) {
            ++stats.rawVehicle;
        }

        Vec3 direction = Normalize(ToVec3(light.m_vecDirection));
        bool hasDirection = Length(direction) > 1e-5f;
        const Vec3 forward = hasVehicle ? VehicleForward(vehicle) : Vec3{};

        LightKind kind = LightKind::Point;
        bool enabled = true;
        if (type == 0) {
            if (hasVehicle) {
                if (!config.enableVehicleLights) {
                    enabled = false;
                } else {
                    kind = IsRedDominant(color) ? LightKind::VehicleTaillight
                                                : LightKind::VehicleHeadlight;
                }
            } else if (!config.enablePointLights) {
                enabled = false;
            } else {
                kind = LightKind::Point;
            }
        } else {
            if (hasVehicle && !hasDirection) {
                direction = forward;
                hasDirection = Length(direction) > 1e-5f;
            }
            if (!hasDirection) {
                ++stats.droppedInvalid;
                continue;
            }
            if (hasVehicle) {
                if (!config.enableVehicleLights) {
                    enabled = false;
                } else {
                    const float forwardDot = direction.x * forward.x + direction.y * forward.y +
                                             direction.z * forward.z;
                    kind = (IsRedDominant(color) || forwardDot < -0.25f)
                               ? LightKind::VehicleTaillight
                               : LightKind::VehicleHeadlight;
                }
            } else if (!config.enableSunDirectionalLights) {
                enabled = false;
            } else {
                kind = LightKind::SunDirectional;
            }
        }

        if (!enabled) {
            ++stats.droppedDisabled;
            continue;
        }

        float intensityMultiplier = 1.0f;
        switch (kind) {
        case LightKind::VehicleHeadlight:
        case LightKind::VehicleTaillight:
            intensityMultiplier = config.vehicleLightsIntensity;
            break;
        case LightKind::SunDirectional:
            intensityMultiplier = config.sunDirectionalLightsIntensity;
            break;
        case LightKind::Point:
        default:
            intensityMultiplier = config.pointLightsIntensityMultiplier;
            break;
        }

        LightCandidate candidate;
        candidate.sourceType = type;
        candidate.sourceVehicle = hasVehicle;
        candidate.position = ToVec3(light.m_vecPosn);
        candidate.color = normalizedColor;
        candidate.range = range;
        candidate.intensity = std::min(maxColor, 1.0f) * intensityMultiplier;
        candidate.kind = kind;
        candidate.direction = direction;
        candidate.hasDirection = hasDirection;
        if (kind == LightKind::VehicleHeadlight || kind == LightKind::VehicleTaillight) {
            candidate.cosInner =
                std::cos(config.vehicleSpotInnerDegrees * 3.14159265f / 180.0f);
            candidate.cosOuter =
                std::cos(config.vehicleSpotOuterDegrees * 3.14159265f / 180.0f);
        } else {
            candidate.cosInner = 1.0f;
            candidate.cosOuter = 0.0f;
        }

        switch (candidate.kind) {
        case LightKind::VehicleHeadlight:
            ++stats.identifiedVehicleHeadlight;
            break;
        case LightKind::VehicleTaillight:
            ++stats.identifiedVehicleTaillight;
            break;
        case LightKind::SunDirectional:
            ++stats.identifiedSunDirectional;
            break;
        case LightKind::Point:
            ++stats.identifiedPoint;
            break;
        case LightKind::Searchlight:
            ++stats.identifiedSearchlight;
            break;
        case LightKind::Sun:
        default:
            break;
        }
        out.push_back(candidate);
    }
}
void GameLightCollector::CollectSearchlights(const LightingConfig& config,
                                             std::vector<LightCandidate>& out,
                                             LightDebugStats& stats, bool logDetails) {
    (void)logDetails;
    const unsigned int count =
        std::min<unsigned int>(CTheScripts::NumberOfScriptSearchLights, 8u);
    if (!CTheScripts::ScriptSearchLightArray) {
        return;
    }

    for (unsigned int i = 0; i < count; ++i) {
        const tScriptSearchlight& searchlight = CTheScripts::ScriptSearchLightArray[i];
        if (!searchlight.bUsed) {
            continue;
        }

        const Vec3 position = ToVec3(searchlight.position);
        const Vec3 target = ToVec3(searchlight.target);
        Vec3 direction{target.x - position.x, target.y - position.y, target.z - position.z};
        const float distance = Length(direction);
        if (distance < 0.1f) {
            ++stats.droppedInvalid;
            continue;
        }
        direction.x /= distance;
        direction.y /= distance;
        direction.z /= distance;

        const float outerAngle =
            std::atan2(std::max(searchlight.targetRadius, 0.1f), distance);
        const float innerAngle = std::atan2(std::max(searchlight.baseRadius, 0.0f), distance);

        LightCandidate candidate;
        candidate.kind = LightKind::Searchlight;
        candidate.sourceType = 1;
        candidate.position = position;
        candidate.direction = direction;
        candidate.hasDirection = true;
        candidate.color = config.searchlightColor;
        candidate.range = distance + std::max(searchlight.targetRadius, 0.0f) + 1.0f;
        // Script searchlights expose no source intensity field. Treat their
        // baseline brightness as 1.0 and apply the configured multiplier on top.
        constexpr float kBaseScriptSearchlightIntensity = 1.0f;
        candidate.intensity =
            kBaseScriptSearchlightIntensity * config.searchlightsIntensity;
        candidate.cosOuter = std::cos(std::clamp(outerAngle, 0.001f, 1.55f));
        candidate.cosInner =
            std::cos(std::clamp(std::max(innerAngle, outerAngle * 0.35f), 0.001f, 1.54f));
        candidate.cosInner = std::min(1.0f, std::max(candidate.cosInner,
                                                     candidate.cosOuter + 1e-3f));
        ++stats.identifiedSearchlight;
        out.push_back(candidate);
    }

    // Police helicopter searchlights live in CHeli::HeliSearchLights, separate
    // from the script searchlight array. These are the white cones that were
    // previously missing from both the selected lights and the SearchLight
    // debug view.
    const unsigned int heliCount =
        std::min<unsigned int>(CHeli::NumberOfSearchLights, 4u);
    const tHeliLight* heliLights = CHeli::HeliSearchLights;
    if (heliLights) {
        for (unsigned int i = 0; i < heliCount; ++i) {
            const tHeliLight& light = heliLights[i];
            const Vec3 position = ToVec3(light.m_vecOrigin);
            const Vec3 target = ToVec3(light.m_vecTarget);
            Vec3 direction{target.x - position.x, target.y - position.y,
                           target.z - position.z};
            const float distance = Length(direction);
            if (distance < 0.1f) {
                ++stats.droppedInvalid;
                continue;
            }
            direction.x /= distance;
            direction.y /= distance;
            direction.z /= distance;

            const float targetRadius = std::max(light.m_fTargetRadius, 0.1f);
            const float outerAngle = std::atan2(targetRadius, distance);
            const float innerAngle = outerAngle * 0.45f;
            const float power = light.m_fPower > 0.001f ? light.m_fPower : 1.0f;

            LightCandidate candidate;
            candidate.kind = LightKind::Searchlight;
            candidate.sourceType = 1;
            candidate.position = position;
            candidate.direction = direction;
            candidate.hasDirection = true;
            candidate.color = config.searchlightColor;
            candidate.range = distance + targetRadius + 1.0f;
            candidate.intensity = config.searchlightsIntensity * power;
            candidate.cosOuter = std::cos(std::clamp(outerAngle, 0.001f, 1.55f));
            candidate.cosInner =
                std::cos(std::clamp(innerAngle, 0.001f, 1.54f));
            candidate.cosInner = std::min(1.0f, std::max(candidate.cosInner,
                                                         candidate.cosOuter + 1e-3f));
            ++stats.identifiedSearchlight;
            out.push_back(candidate);
        }
    }
}

void GameLightCollector::CollectSun(const LightingConfig& config, LightFrame& out,
                                    LightDebugStats& stats) {
    const CColourSet& colours = CTimeCycle::m_CurrentColours;
    out.ambientEnabled = config.enableAmbientLight;
    if (config.enableAmbientLight) {
        out.ambient = {colours.m_fAmbientRed * config.ambientIntensity,
                       colours.m_fAmbientGreen * config.ambientIntensity,
                       colours.m_fAmbientBlue * config.ambientIntensity};
    } else {
        out.ambient = {};
    }

    if (!config.enableSunDirectionalLights) {
        out.sunIntensity = 0.0f;
        return;
    }

    // Use the timecyc sun direction first. Derive the clock direction only as
    // a last-resort fallback for unusual camera/weather states.
    int storedIndex = CTimeCycle::m_CurrentStoredValue & 0xF;
    Vec3 storedSun{};
    if (CTimeCycle::m_VectorToSun) {
        storedSun = Normalize(ToVec3(CTimeCycle::m_VectorToSun[storedIndex]));
    }
    const Vec3 rawSun = Normalize(ToVec3(CTimeCycle::m_vecDirnLightToSun));
    const float gameMinutes = static_cast<float>(CClock::ms_nGameClockHours) * 60.0f +
                              static_cast<float>(CClock::ms_nGameClockMinutes);
    const float sunAngle = 2.0f * 3.14159265358979f * gameMinutes / (24.0f * 60.0f);
    const Vec3 clockSun = Normalize(
        Vec3{std::sin(sunAngle), 1.0f, 0.2f - std::cos(sunAngle)});
    Vec3 sunVector = storedSun;
    if (Length(sunVector) < 1e-5f) {
        sunVector = rawSun;
    }
    if (Length(sunVector) < 1e-5f) {
        sunVector = clockSun;
    }
    if (Length(sunVector) < 1e-5f) {
        out.sunIntensity = 0.0f;
        return;
    }

    const float weather =
        std::clamp((1.0f - CWeather::CloudCoverage * 0.55f) * (1.0f - CWeather::Rain * 0.5f),
                   0.0f, 1.0f);
    const Vec3 sunCore{static_cast<float>(colours.m_nSunCoreRed) / 255.0f,
                       static_cast<float>(colours.m_nSunCoreGreen) / 255.0f,
                       static_cast<float>(colours.m_nSunCoreBlue) / 255.0f};
    const float maxColor = MaxComponent(sunCore);
    if (maxColor <= 1e-5f) {
        out.sunIntensity = 0.0f;
        return;
    }

    out.sunDirection = sunVector;
    out.sunColor = NormalizeColor(sunCore, maxColor);
    out.sunIntensity =
        std::min(maxColor, 1.0f) * config.sunDirectionalLightsIntensity * weather;
    if (out.sunIntensity > 0.0f) {
        ++stats.identifiedSun;
    }
}

} // namespace uipbr

