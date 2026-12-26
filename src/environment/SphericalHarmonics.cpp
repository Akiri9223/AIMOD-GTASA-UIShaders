#include "environment/SphericalHarmonics.h"

#include <algorithm>
#include <cmath>

namespace uipbr {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kY00 = 0.28209479177387814;
constexpr double kY1 = 0.4886025119029199;
constexpr double kY2 = 1.0925484305920792;
constexpr double kY20 = 0.31539156525252005;
constexpr double kY22 = 0.5462742152960396;

constexpr float kA0 = static_cast<float>(kPi);
constexpr float kA1 = static_cast<float>(2.0 * kPi / 3.0);
constexpr float kA2 = static_cast<float>(kPi / 4.0);

} // namespace

SH9 SH9::FromAmbient(const Vec3& ambient) {
    SH9 result;
    // A constant environment L has L00 = L * sqrt(4*pi).
    const float scale = 3.544907701811032f;
    result.coefficients[0] = {ambient.x * scale, ambient.y * scale, ambient.z * scale};
    return result;
}

SH9 SH9::FromCubeFaces(const float* const faces[6], int faceSize, const Vec3 faceRight[6],
                       const Vec3 faceUp[6], const Vec3 faceForward[6]) {
    if (!faces || faceSize <= 0 || !faceRight || !faceUp || !faceForward) {
        return {};
    }

    std::array<double, 27> accum{};
    int samples = 0;
    for (int face = 0; face < 6; ++face) {
        const float* pixels = faces[face];
        if (!pixels) {
            continue;
        }
        for (int y = 0; y < faceSize; ++y) {
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(faceSize) * 2.0f -
                            1.0f;
            for (int x = 0; x < faceSize; ++x) {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(faceSize) *
                                    2.0f -
                                1.0f;
                // faceUp is world screen-up (the top of a D3D cubemap face);
                // the image row index increases downward, hence -v.
                Vec3 direction{
                    faceForward[face].x + faceRight[face].x * u - faceUp[face].x * v,
                    faceForward[face].y + faceRight[face].y * u - faceUp[face].y * v,
                    faceForward[face].z + faceRight[face].z * u - faceUp[face].z * v,
                };
                const float lengthSq =
                    direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
                if (lengthSq < 1e-12f) {
                    continue;
                }
                const float invLength = 1.0f / std::sqrt(lengthSq);
                direction.x *= invLength;
                direction.y *= invLength;
                direction.z *= invLength;

                const std::size_t index =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(faceSize) +
                     static_cast<std::size_t>(x)) *
                    3u;
                const Vec3 radiance{pixels[index + 0], pixels[index + 1], pixels[index + 2]};
                AccumulateSH9(direction, radiance, accum);
                ++samples;
            }
        }
    }
    return FinalizeSH9(accum, samples);
}

void AccumulateSH9(const Vec3& direction, const Vec3& radiance,
                   std::array<double, 27>& accum) {
    const double x = direction.x;
    const double y = direction.y;
    const double z = direction.z;
    const double basis[9] = {
        kY00,
        kY1 * y,
        kY1 * z,
        kY1 * x,
        kY2 * x * y,
        kY2 * y * z,
        kY20 * (3.0 * z * z - 1.0),
        kY2 * x * z,
        kY22 * (x * x - y * y),
    };
    for (int i = 0; i < 9; ++i) {
        accum[static_cast<std::size_t>(i) * 3u + 0u] +=
            static_cast<double>(radiance.x) * basis[i];
        accum[static_cast<std::size_t>(i) * 3u + 1u] +=
            static_cast<double>(radiance.y) * basis[i];
        accum[static_cast<std::size_t>(i) * 3u + 2u] +=
            static_cast<double>(radiance.z) * basis[i];
    }
}

SH9 FinalizeSH9(const std::array<double, 27>& accum, int sampleCount) {
    SH9 result;
    if (sampleCount <= 0) {
        return result;
    }
    // Standard projection: C_lm = integral(L * Y_lm) dOmega.
    const double factor = 4.0 * kPi / static_cast<double>(sampleCount);
    for (int i = 0; i < 9; ++i) {
        result.coefficients[static_cast<std::size_t>(i)] = {
            static_cast<float>(accum[static_cast<std::size_t>(i) * 3u + 0u] * factor),
            static_cast<float>(accum[static_cast<std::size_t>(i) * 3u + 1u] * factor),
            static_cast<float>(accum[static_cast<std::size_t>(i) * 3u + 2u] * factor),
        };
    }
    return result;
}

Vec3 SH9::EvaluateIrradiance(const Vec3& normal) const {
    const float x = normal.x;
    const float y = normal.y;
    const float z = normal.z;
    const float basis[9] = {
        static_cast<float>(kY00),
        static_cast<float>(kY1) * y,
        static_cast<float>(kY1) * z,
        static_cast<float>(kY1) * x,
        static_cast<float>(kY2) * x * y,
        static_cast<float>(kY2) * y * z,
        static_cast<float>(kY20) * (3.0f * z * z - 1.0f),
        static_cast<float>(kY2) * x * z,
        static_cast<float>(kY22) * (x * x - y * y),
    };
    // Return irradiance/pi, the diffuse BRDF factor. A0/pi = 1,
    // A1/pi = 2/3, A2/pi = 1/4.
    const float scale[9] = {1.0f, 0.6666667f, 0.6666667f, 0.6666667f, 0.25f,
                            0.25f, 0.25f, 0.25f, 0.25f};

    Vec3 result{};
    for (int i = 0; i < 9; ++i) {
        const float weight = basis[i] * scale[i];
        result.x += coefficients[static_cast<std::size_t>(i)].x * weight;
        result.y += coefficients[static_cast<std::size_t>(i)].y * weight;
        result.z += coefficients[static_cast<std::size_t>(i)].z * weight;
    }
    return result;
}

} // namespace uipbr
