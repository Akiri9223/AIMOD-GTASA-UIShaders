#pragma once

#include "config/Config.h"
#include "lighting/LightTypes.h"
#include "render/PbrRenderer.h"

class CPointLight;

namespace uipbr {

// Reads the game's existing light state. It never creates or modifies game
// lights. The collection point is the whole virtual UI plane in front of the
// camera; the shader evaluates each light per pixel.
class GameLightCollector {
public:
    // pointLights/pointLightCount can be supplied from a captured per-frame
    // snapshot. Passing null uses CPointLights::aLights/NumLights directly.
    void Collect(const CameraFrame& camera, float virtualDistance, const LightingConfig& config,
                 LightFrame& out, LightDebugStats* stats = nullptr, bool logDetails = false,
                 const CPointLight* pointLights = nullptr, unsigned int pointLightCount = 0) const;

private:
    static void CollectPointLights(const LightingConfig& config,
                                   std::vector<LightCandidate>& out, LightDebugStats& stats,
                                   bool logDetails, const CPointLight* pointLights,
                                   unsigned int pointLightCount);
    static void CollectSearchlights(const LightingConfig& config,
                                    std::vector<LightCandidate>& out, LightDebugStats& stats,
                                    bool logDetails);
    static void CollectSun(const LightingConfig& config, LightFrame& out,
                           LightDebugStats& stats);
};

} // namespace uipbr
