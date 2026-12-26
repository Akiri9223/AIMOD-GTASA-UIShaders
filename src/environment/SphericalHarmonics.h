#pragma once

#include "config/Config.h"

#include <array>

namespace uipbr {

// Order-3 (9 coefficient) spherical harmonics used for diffuse irradiance.
// Coefficients are stored in the standard SH basis order:
// L00, L1-1, L10, L11, L2-2, L2-1, L20, L21, L22.
struct SH9 {
    std::array<Vec3, 9> coefficients{};

    static SH9 FromAmbient(const Vec3& ambient);
    // faces contains six tightly packed RGB float images (no alpha).
    static SH9 FromCubeFaces(const float* const faces[6], int faceSize,
                             const Vec3 faceRight[6], const Vec3 faceUp[6],
                             const Vec3 faceForward[6]);
    Vec3 EvaluateIrradiance(const Vec3& normal) const;
};

// Samples a normalized direction and accumulates into the provided coefficients.
// Exposed for unit tests and the CPU cubemap analyzer.
void AccumulateSH9(const Vec3& direction, const Vec3& radiance, std::array<double, 27>& accum);
SH9 FinalizeSH9(const std::array<double, 27>& accum, int sampleCount);

} // namespace uipbr
