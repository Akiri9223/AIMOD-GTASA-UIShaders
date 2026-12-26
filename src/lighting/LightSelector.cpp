#include "lighting/LightTypes.h"

#include <algorithm>
#include <cmath>

namespace uipbr {
namespace {

float LengthSquared(const Vec3& value) {
    return value.x * value.x + value.y * value.y + value.z * value.z;
}

float Saturate(float value) {
    return std::clamp(value, 0.0f, 1.0f);
}

Vec3 ClosestPointInBounds(const Vec3& point, const LightBounds& bounds) {
    return {std::clamp(point.x, bounds.min.x, bounds.max.x),
            std::clamp(point.y, bounds.min.y, bounds.max.y),
            std::clamp(point.z, bounds.min.z, bounds.max.z)};
}

bool IsSpotKind(const LightCandidate& light) {
    switch (light.kind) {
    case LightKind::VehicleHeadlight:
    case LightKind::SunDirectional:
    case LightKind::Searchlight:
        return true;
    case LightKind::VehicleTaillight:
        return light.hasDirection;
    case LightKind::Point:
    case LightKind::Sun:
    default:
        return false;
    }
}

} // namespace

float LightSelector::Rank(const LightCandidate& light, const LightBounds& bounds) {
    const Vec3 closest = ClosestPointInBounds(light.position, bounds);
    const Vec3 delta{light.position.x - closest.x, light.position.y - closest.y,
                     light.position.z - closest.z};
    const float distanceSq = LengthSquared(delta);
    const float range = std::max(light.range, 0.01f);
    const float rangeSq = range * range;
    if (distanceSq > rangeSq) {
        return 0.0f;
    }

    // This is a priority score only. It must not be written to the light data
    // as attenuation: the pixel shader evaluates attenuation per pixel, and
    // applying it here as well would double-darken every light.
    //
    // No cone test is performed on the CPU. The closest point of an AABB can
    // lie outside a spotlight cone while another pixel of the UI plane is
    // inside it; the shader evaluates the actual per-pixel cone.
    const float rangePriority = Saturate(1.0f - distanceSq / rangeSq);
    const float intensity = std::max(light.intensity, 0.0f);
    return intensity * (0.25f + 0.75f * rangePriority);
}

void LightSelector::Select(const std::vector<LightCandidate>& candidates,
                           const LightBounds& bounds, int maxPointLights, int maxVehicleLights,
                           int maxSearchlights, int maxSunDirectionalLights,
                           LightFrame& out, LightDebugStats* stats) {
    // Preserve sun/ambient/ambientIntensity prepared by CollectSun(). Earlier
    // versions did "out = {}" here, which silently erased the sun and ambient.
    out.points = {};
    out.spots = {};
    out.pointCount = 0;
    out.spotCount = 0;
    out.vehicleCount = 0;
    out.searchlightCount = 0;
    out.sunDirectionalCount = 0;

    maxPointLights = std::clamp(maxPointLights, 0, kMaxPointLights);
    maxVehicleLights = std::clamp(maxVehicleLights, 0, kMaxVehicleLights);
    maxSearchlights = std::clamp(maxSearchlights, 0, kMaxSearchlights);
    maxSunDirectionalLights =
        std::clamp(maxSunDirectionalLights, 0, kMaxSunDirectionalLights);

    struct Ranked {
        const LightCandidate* light = nullptr;
        float score = 0.0f;
    };

    std::vector<Ranked> points;
    std::vector<Ranked> vehicles;
    std::vector<Ranked> searchlights;
    std::vector<Ranked> directionals;
    points.reserve(candidates.size());
    vehicles.reserve(candidates.size());
    searchlights.reserve(candidates.size());
    directionals.reserve(candidates.size());

    for (const auto& light : candidates) {
        const float score = Rank(light, bounds);
        if (score <= 0.0f) {
            if (stats) {
                ++stats->droppedOutOfRange;
            }
            continue;
        }

        if (IsSpotKind(light)) {
            switch (light.kind) {
            case LightKind::VehicleHeadlight:
            case LightKind::VehicleTaillight:
                vehicles.push_back({&light, score});
                break;
            case LightKind::SunDirectional:
                directionals.push_back({&light, score});
                break;
            case LightKind::Searchlight:
                searchlights.push_back({&light, score});
                break;
            default:
                break;
            }
        } else {
            points.push_back({&light, score});
        }
    }

    const auto byScore = [](const Ranked& a, const Ranked& b) { return a.score > b.score; };
    std::sort(points.begin(), points.end(), byScore);
    std::sort(vehicles.begin(), vehicles.end(), byScore);
    std::sort(searchlights.begin(), searchlights.end(), byScore);
    std::sort(directionals.begin(), directionals.end(), byScore);

    for (const auto& ranked : points) {
        if (out.pointCount >= maxPointLights) {
            continue;
        }
        const auto& light = *ranked.light;
        auto& target = out.points[static_cast<std::size_t>(out.pointCount++)];
        target.position = light.position;
        target.range = std::max(light.range, 0.01f);
        target.color = light.color;
        target.intensity = std::max(light.intensity, 0.0f);
        if (stats) ++stats->selectedPoints;
    }

    const auto appendSpot = [&out](const LightCandidate& light) {
        if (out.spotCount >= kMaxSpotLights) {
            return false;
        }
        auto& target = out.spots[static_cast<std::size_t>(out.spotCount++)];
        target.position = light.position;
        target.range = std::max(light.range, 0.01f);
        target.direction = light.direction;
        target.cosOuter = light.cosOuter;
        target.cosInner = light.cosInner;
        target.color = light.color;
        target.intensity = std::max(light.intensity, 0.0f);
        return true;
    };

    for (int i = 0; i < maxVehicleLights && i < static_cast<int>(vehicles.size()); ++i) {
        if (appendSpot(*vehicles[static_cast<std::size_t>(i)].light)) {
            ++out.vehicleCount;
            if (stats) ++stats->selectedVehicles;
        }
    }
    for (int i = 0; i < maxSearchlights && i < static_cast<int>(searchlights.size()); ++i) {
        if (appendSpot(*searchlights[static_cast<std::size_t>(i)].light)) {
            ++out.searchlightCount;
            if (stats) ++stats->selectedSearchlights;
        }
    }
    for (int i = 0; i < maxSunDirectionalLights &&
                    i < static_cast<int>(directionals.size()); ++i) {
        if (appendSpot(*directionals[static_cast<std::size_t>(i)].light)) {
            ++out.sunDirectionalCount;
            if (stats) ++stats->selectedSunDirectionals;
        }
    }

    if (stats) {
        stats->droppedBudget +=
            static_cast<unsigned int>(std::max(0, static_cast<int>(points.size()) - maxPointLights));
        stats->droppedBudget += static_cast<unsigned int>(
            std::max(0, static_cast<int>(vehicles.size()) - maxVehicleLights));
        stats->droppedBudget += static_cast<unsigned int>(
            std::max(0, static_cast<int>(searchlights.size()) - maxSearchlights));
        stats->droppedBudget += static_cast<unsigned int>(
            std::max(0, static_cast<int>(directionals.size()) - maxSunDirectionalLights));
    }
}

} // namespace uipbr
