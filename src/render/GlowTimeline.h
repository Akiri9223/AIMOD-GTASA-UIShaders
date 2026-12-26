#pragma once

#include <algorithm>
#include <cmath>

namespace uipbr {

inline float WrapGlowHour(float hour) {
    hour = std::fmod(hour, 24.0f);
    if (hour < 0.0f) {
        hour += 24.0f;
    }
    return hour;
}

inline float SmoothGlowRamp(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Returns a factor in [0,1] from the cyclic game-clock schedule:
//   StartTime -> FullTime       smooth ramp up 0..1
//   FullTime -> FadeStartTime   full 1
//   FadeStartTime -> EndTime    smooth ramp down 1..0
//   EndTime -> StartTime        off 0
// Times are game-clock hours in [0,24); the windows may cross midnight, for
// example 19 -> 20 -> 5 -> 6.
inline float EvaluateGlowTimeFactor(float hour, float startTime, float fullTime,
                                    float fadeStartTime, float endTime) {
    const float start = WrapGlowHour(startTime);
    const float full = WrapGlowHour(fullTime);
    const float fadeStart = WrapGlowHour(fadeStartTime);
    const float end = WrapGlowHour(endTime);

    float up = WrapGlowHour(full - start);
    float hold = WrapGlowHour(fadeStart - full);
    float down = WrapGlowHour(end - fadeStart);
    float total = up + hold + down;
    if (total > 24.0f) {
        const float scale = 24.0f / total;
        up *= scale;
        hold *= scale;
        down *= scale;
        total = 24.0f;
    }
    if (total <= 1e-4f) {
        return 0.0f;
    }

    float relative = WrapGlowHour(hour - start);
    if (relative < up) {
        return SmoothGlowRamp(relative / up);
    }
    relative -= up;
    if (relative < hold) {
        return 1.0f;
    }
    relative -= hold;
    if (relative < down) {
        return 1.0f - SmoothGlowRamp(relative / down);
    }
    return 0.0f;
}

} // namespace uipbr
