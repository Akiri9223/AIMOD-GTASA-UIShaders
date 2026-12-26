#include "graphics/TextureLoader.h"

#include "common/StringUtil.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <vector>

namespace uipbr {
namespace {

bool CreateFromRGBA(IDirect3DDevice9* device, int width, int height, const std::uint8_t* rgba,
                    IDirect3DTexture9** out, std::string& error) {
    if (!device || !rgba || !out || width <= 0 || height <= 0) {
        error = "invalid RGBA input";
        return false;
    }

    IDirect3DTexture9* texture = nullptr;
    if (FAILED(device->CreateTexture(static_cast<UINT>(width), static_cast<UINT>(height), 1, 0,
                                     D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) {
        error = "IDirect3DDevice9::CreateTexture failed";
        return false;
    }

    D3DLOCKED_RECT locked{};
    if (FAILED(texture->LockRect(0, &locked, nullptr, 0))) {
        texture->Release();
        error = "IDirect3DTexture9::LockRect failed";
        return false;
    }

    for (int y = 0; y < height; ++y) {
        auto* dst = static_cast<std::uint8_t*>(locked.pBits) + static_cast<std::size_t>(y) *
                                                               static_cast<std::size_t>(locked.Pitch);
        const std::uint8_t* src = rgba + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
        for (int x = 0; x < width; ++x) {
            // D3DFMT_A8R8G8B8 is B,G,R,A in memory.
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
            dst += 4;
            src += 4;
        }
    }

    texture->UnlockRect(0);
    *out = texture;
    return true;
}

int CalculateMipLevels(int width, int height) {
    int levels = 1;
    while (width > 1 || height > 1) {
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
        ++levels;
    }
    return levels;
}

bool WriteRGBAAtLevel(IDirect3DTexture9* texture, int level, int width, int height,
                      const std::vector<std::uint8_t>& rgba, std::string& error) {
    D3DLOCKED_RECT locked{};
    if (FAILED(texture->LockRect(static_cast<UINT>(level), &locked, nullptr, 0))) {
        error = "IDirect3DTexture9::LockRect failed for roughness mip level";
        return false;
    }
    for (int y = 0; y < height; ++y) {
        auto* dst = static_cast<std::uint8_t*>(locked.pBits) +
                    static_cast<std::size_t>(y) * static_cast<std::size_t>(locked.Pitch);
        const std::uint8_t* src =
            rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
        for (int x = 0; x < width; ++x) {
            // D3DFMT_A8R8G8B8 is B,G,R,A in memory.
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
            dst += 4;
            src += 4;
        }
    }
    texture->UnlockRect(static_cast<UINT>(level));
    return true;
}

bool CreateRoughnessMipped(IDirect3DDevice9* device, int width, int height,
                           const std::uint8_t* rgba, IDirect3DTexture9** out,
                           std::string& error) {
    if (!device || !rgba || !out || width <= 0 || height <= 0) {
        error = "invalid roughness RGBA input";
        return false;
    }

    int levels = CalculateMipLevels(width, height);
    IDirect3DTexture9* texture = nullptr;
    HRESULT result = device->CreateTexture(static_cast<UINT>(width), static_cast<UINT>(height),
                                            static_cast<UINT>(levels), 0, D3DFMT_A8R8G8B8,
                                            D3DPOOL_MANAGED, &texture, nullptr);
    if (FAILED(result) && levels > 1) {
        // Some drivers reject explicit mip counts for non-power-of-two sizes.
        // Keep the original data and let the sampler use LOD 0.
        levels = 1;
        result = device->CreateTexture(static_cast<UINT>(width), static_cast<UINT>(height), 1, 0,
                                       D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr);
    }
    if (FAILED(result) || !texture) {
        error = "IDirect3DDevice9::CreateTexture failed for roughness";
        return false;
    }

    std::vector<std::uint8_t> current(
        rgba, rgba + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    int currentWidth = width;
    int currentHeight = height;
    for (int level = 0; level < levels; ++level) {
        if (!WriteRGBAAtLevel(texture, level, currentWidth, currentHeight, current, error)) {
            texture->Release();
            return false;
        }
        if (level + 1 >= levels) {
            break;
        }

        const int nextWidth = std::max(1, currentWidth / 2);
        const int nextHeight = std::max(1, currentHeight / 2);
        std::vector<std::uint8_t> next(
            static_cast<std::size_t>(nextWidth) * static_cast<std::size_t>(nextHeight) * 4u, 0);
        for (int y = 0; y < nextHeight; ++y) {
            for (int x = 0; x < nextWidth; ++x) {
                float sumRPower = 0.0f;
                float sumG = 0.0f;
                float sumB = 0.0f;
                float sumA = 0.0f;
                for (int oy = 0; oy < 2; ++oy) {
                    const int sy = std::min(currentHeight - 1, y * 2 + oy);
                    for (int ox = 0; ox < 2; ++ox) {
                        const int sx = std::min(currentWidth - 1, x * 2 + ox);
                        const std::uint8_t* p =
                            current.data() +
                            (static_cast<std::size_t>(sy) * static_cast<std::size_t>(currentWidth) +
                             static_cast<std::size_t>(sx)) *
                                4u;
                        const float r = static_cast<float>(p[0]) / 255.0f;
                        const float r2 = r * r;
                        sumRPower += r2 * r2;
                        sumG += static_cast<float>(p[1]) / 255.0f;
                        sumB += static_cast<float>(p[2]) / 255.0f;
                        sumA += static_cast<float>(p[3]) / 255.0f;
                    }
                }
                // GGX alpha filtering approximation: roughness = sqrt(alpha),
                // so averaging alpha^2 = roughness^4 and taking the fourth
                // root preserves the specular lobe energy of the low mip.
                const float rOut = std::pow(std::clamp(sumRPower * 0.25f, 0.0f, 1.0f), 0.25f);
                const float gOut = sumG * 0.25f;
                const float bOut = sumB * 0.25f;
                const float aOut = sumA * 0.25f;
                std::uint8_t* dst =
                    next.data() +
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(nextWidth) +
                     static_cast<std::size_t>(x)) *
                        4u;
                dst[0] = static_cast<std::uint8_t>(std::clamp(rOut * 255.0f + 0.5f, 0.0f, 255.0f));
                dst[1] = static_cast<std::uint8_t>(std::clamp(gOut * 255.0f + 0.5f, 0.0f, 255.0f));
                dst[2] = static_cast<std::uint8_t>(std::clamp(bOut * 255.0f + 0.5f, 0.0f, 255.0f));
                dst[3] = static_cast<std::uint8_t>(std::clamp(aOut * 255.0f + 0.5f, 0.0f, 255.0f));
            }
        }
        current.swap(next);
        currentWidth = nextWidth;
        currentHeight = nextHeight;
    }
    *out = texture;
    return true;
}

} // namespace

bool TextureLoader::ReadFileBytes(const std::filesystem::path& path, std::string& out,
                                  std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        error = "cannot open " + PathToUtf8(path);
        return false;
    }
    stream.seekg(0, std::ios::end);
    const std::streamoff size = stream.tellg();
    if (size <= 0 || size > 64 * 1024 * 1024) {
        error = "invalid file size";
        return false;
    }
    stream.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(size));
    stream.read(out.data(), size);
    if (!stream.good()) {
        error = "read failed";
        return false;
    }
    return true;
}

IDirect3DTexture9* TextureLoader::LoadPng(IDirect3DDevice9* device,
                                          const std::filesystem::path& path, std::string& error) {
    std::string bytes;
    if (!ReadFileBytes(path, bytes, error)) {
        return nullptr;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                            static_cast<int>(bytes.size()), &width, &height,
                                            &channels, STBI_rgb_alpha);
    if (!pixels) {
        error = std::string("stb_image: ") + (stbi_failure_reason() ? stbi_failure_reason() : "decode failed");
        return nullptr;
    }
    if (width > 8192 || height > 8192) {
        stbi_image_free(pixels);
        error = "image is larger than 8192 pixels";
        return nullptr;
    }

    IDirect3DTexture9* texture = nullptr;
    if (!CreateFromRGBA(device, width, height, pixels, &texture, error)) {
        stbi_image_free(pixels);
        return nullptr;
    }
    stbi_image_free(pixels);
    return texture;
}

IDirect3DTexture9* TextureLoader::LoadPngRoughness(IDirect3DDevice9* device,
                                                   const std::filesystem::path& path,
                                                   std::string& error) {
    std::string bytes;
    if (!ReadFileBytes(path, bytes, error)) {
        return nullptr;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                            static_cast<int>(bytes.size()), &width, &height,
                                            &channels, STBI_rgb_alpha);
    if (!pixels) {
        error = std::string("stb_image: ") +
                (stbi_failure_reason() ? stbi_failure_reason() : "decode failed");
        return nullptr;
    }
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
        stbi_image_free(pixels);
        error = "invalid roughness image size";
        return nullptr;
    }

    IDirect3DTexture9* texture = nullptr;
    if (!CreateRoughnessMipped(device, width, height, pixels, &texture, error)) {
        stbi_image_free(pixels);
        return nullptr;
    }
    stbi_image_free(pixels);
    return texture;
}

IDirect3DCubeTexture9* TextureLoader::LoadCubemapPng(IDirect3DDevice9* device,
                                                     const std::filesystem::path& path,
                                                     int& mipCount, std::string& error) {
    mipCount = 1;
    if (!device) {
        error = "null D3D device";
        return nullptr;
    }

    std::string bytes;
    if (!ReadFileBytes(path, bytes, error)) {
        return nullptr;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                            static_cast<int>(bytes.size()), &width, &height,
                                            &channels, STBI_rgb_alpha);
    if (!pixels) {
        error = std::string("stb_image: ") +
                (stbi_failure_reason() ? stbi_failure_reason() : "decode failed");
        return nullptr;
    }
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
        stbi_image_free(pixels);
        error = "invalid cubemap image size";
        return nullptr;
    }

    enum class Layout {
        Equirectangular,
        HorizontalCross,
        VerticalCross,
        HorizontalStrip,
        VerticalStrip,
    };

    Layout layout = Layout::Equirectangular;
    int faceSize = 0;
    if (width == height * 2) {
        layout = Layout::Equirectangular;
        faceSize = height / 2;
    } else if (width == height * 6) {
        layout = Layout::HorizontalStrip;
        faceSize = height;
    } else if (height == width * 6) {
        layout = Layout::VerticalStrip;
        faceSize = width;
    } else if (width * 3 == height * 4) {
        layout = Layout::HorizontalCross;
        faceSize = width / 4;
    } else if (width * 4 == height * 3) {
        layout = Layout::VerticalCross;
        faceSize = width / 3;
    } else {
        stbi_image_free(pixels);
        error = "unsupported cubemap.png aspect ratio (use 2:1 equirect, 4:3 horizontal cross, "
                "3:4 vertical cross, 6:1 or 1:6 strip)";
        return nullptr;
    }

    if (faceSize < 4 || faceSize > 1024 || (faceSize & (faceSize - 1)) != 0) {
        stbi_image_free(pixels);
        error = "cubemap face size must be a power of two in 4..1024";
        return nullptr;
    }

    const std::size_t faceBytes =
        static_cast<std::size_t>(faceSize) * static_cast<std::size_t>(faceSize) * 4u;
    std::vector<std::vector<std::uint8_t>> faces(
        6, std::vector<std::uint8_t>(faceBytes, 0));

    const auto sourcePixel = [&](int x, int y) -> const stbi_uc* {
        x = std::clamp(x, 0, width - 1);
        y = std::clamp(y, 0, height - 1);
        return pixels + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                         static_cast<std::size_t>(x)) *
                            4u;
    };

    const auto copyFace = [&](int face, int sx, int sy) {
        for (int y = 0; y < faceSize; ++y) {
            const stbi_uc* src =
                pixels + (static_cast<std::size_t>(sy + y) * static_cast<std::size_t>(width) +
                          static_cast<std::size_t>(sx)) *
                             4u;
            std::uint8_t* dst = faces[static_cast<std::size_t>(face)].data() +
                                static_cast<std::size_t>(y) * static_cast<std::size_t>(faceSize) * 4u;
            std::copy_n(src, static_cast<std::size_t>(faceSize) * 4u, dst);
        }
    };

    if (layout == Layout::HorizontalCross) {
        const int regionX[6] = {2, 0, 1, 1, 1, 3};
        const int regionY[6] = {1, 1, 0, 2, 1, 1};
        for (int face = 0; face < 6; ++face) {
            copyFace(face, regionX[face] * faceSize, regionY[face] * faceSize);
        }
    } else if (layout == Layout::VerticalCross) {
        const int regionX[6] = {2, 0, 1, 1, 1, 1};
        const int regionY[6] = {1, 1, 0, 2, 1, 3};
        for (int face = 0; face < 6; ++face) {
            copyFace(face, regionX[face] * faceSize, regionY[face] * faceSize);
        }
    } else if (layout == Layout::HorizontalStrip) {
        for (int face = 0; face < 6; ++face) {
            copyFace(face, face * faceSize, 0);
        }
    } else if (layout == Layout::VerticalStrip) {
        for (int face = 0; face < 6; ++face) {
            copyFace(face, 0, face * faceSize);
        }
    } else {
        // Fixed cubemap face order/orientation: +X, -X, +Y, -Y, +Z, -Z.
        const float forward[6][3] = {
            {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
            {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f},
        };
        const float up[6][3] = {
            {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},  {0.0f, 0.0f, -1.0f},
            {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f},  {0.0f, 1.0f, 0.0f},
        };
        const float right[6][3] = {
            {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f},
            {1.0f, 0.0f, 0.0f},  {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        };
        constexpr float kPi = 3.14159265358979323846f;
        for (int face = 0; face < 6; ++face) {
            for (int y = 0; y < faceSize; ++y) {
                const float tc = 1.0f - (static_cast<float>(y) + 0.5f) * 2.0f /
                                            static_cast<float>(faceSize);
                for (int x = 0; x < faceSize; ++x) {
                    const float sc = (static_cast<float>(x) + 0.5f) * 2.0f /
                                         static_cast<float>(faceSize) -
                                     1.0f;
                    float dx = forward[face][0] + right[face][0] * sc + up[face][0] * tc;
                    float dy = forward[face][1] + right[face][1] * sc + up[face][1] * tc;
                    float dz = forward[face][2] + right[face][2] * sc + up[face][2] * tc;
                    const float invLength =
                        1.0f / std::sqrt(std::max(dx * dx + dy * dy + dz * dz, 1.0e-8f));
                    dx *= invLength;
                    dy *= invLength;
                    dz *= invLength;

                    float u = std::atan2(dz, dx) / (2.0f * kPi) + 0.5f;
                    const float v = std::acos(std::clamp(dy, -1.0f, 1.0f)) / kPi;
                    u -= std::floor(u);
                    const float fx = u * static_cast<float>(width) - 0.5f;
                    const float fy = v * static_cast<float>(height) - 0.5f;
                    const int x0 = static_cast<int>(std::floor(fx));
                    const int y0 = static_cast<int>(std::floor(fy));
                    const float tx = fx - static_cast<float>(x0);
                    const float ty = fy - static_cast<float>(y0);
                    const int x1 = (x0 + 1 + width) % width;
                    const int y1 = std::clamp(y0 + 1, 0, height - 1);
                    const int xa = (x0 + width) % width;
                    const int ya = std::clamp(y0, 0, height - 1);
                    const stbi_uc* p00 = sourcePixel(xa, ya);
                    const stbi_uc* p10 = sourcePixel(x1, ya);
                    const stbi_uc* p01 = sourcePixel(xa, y1);
                    const stbi_uc* p11 = sourcePixel(x1, y1);
                    std::uint8_t* dst = faces[static_cast<std::size_t>(face)].data() +
                                        (static_cast<std::size_t>(y) *
                                             static_cast<std::size_t>(faceSize) +
                                         static_cast<std::size_t>(x)) *
                                            4u;
                    for (int c = 0; c < 4; ++c) {
                        const float top = p00[c] * (1.0f - tx) + p10[c] * tx;
                        const float bottom = p01[c] * (1.0f - tx) + p11[c] * tx;
                        dst[c] = static_cast<std::uint8_t>(
                            std::clamp(top * (1.0f - ty) + bottom * ty, 0.0f, 255.0f) +
                            0.5f);
                    }
                }
            }
        }
    }
    stbi_image_free(pixels);

    mipCount = 1;
    for (int size = faceSize; size > 1; size /= 2) {
        ++mipCount;
    }

    IDirect3DCubeTexture9* cube = nullptr;
    if (FAILED(device->CreateCubeTexture(static_cast<UINT>(faceSize), static_cast<UINT>(mipCount),
                                         0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube, nullptr))) {
        error = "IDirect3DDevice9::CreateCubeTexture failed";
        return nullptr;
    }

    std::vector<std::vector<std::uint8_t>> levelFaces = faces;
    int levelSize = faceSize;
    for (int level = 0; level < mipCount; ++level) {
        for (int face = 0; face < 6; ++face) {
            D3DLOCKED_RECT locked{};
            if (FAILED(cube->LockRect(static_cast<D3DCUBEMAP_FACES>(face), static_cast<UINT>(level),
                                      &locked, nullptr, 0))) {
                cube->Release();
                error = "IDirect3DCubeTexture9::LockRect failed";
                return nullptr;
            }
            const auto& source = levelFaces[static_cast<std::size_t>(face)];
            for (int y = 0; y < levelSize; ++y) {
                auto* dst = static_cast<std::uint8_t*>(locked.pBits) +
                            static_cast<std::size_t>(y) * static_cast<std::size_t>(locked.Pitch);
                const std::uint8_t* src = source.data() +
                                          static_cast<std::size_t>(y) *
                                              static_cast<std::size_t>(levelSize) * 4u;
                for (int x = 0; x < levelSize; ++x) {
                    dst[0] = src[2];
                    dst[1] = src[1];
                    dst[2] = src[0];
                    dst[3] = src[3];
                    dst += 4;
                    src += 4;
                }
            }
            cube->UnlockRect(static_cast<D3DCUBEMAP_FACES>(face), static_cast<UINT>(level));
        }

        if (level + 1 < mipCount) {
            const int nextSize = levelSize / 2;
            std::vector<std::vector<std::uint8_t>> nextFaces(
                6, std::vector<std::uint8_t>(
                       static_cast<std::size_t>(nextSize) * static_cast<std::size_t>(nextSize) *
                       4u,
                       0));
            for (int face = 0; face < 6; ++face) {
                const auto& source = levelFaces[static_cast<std::size_t>(face)];
                auto& destination = nextFaces[static_cast<std::size_t>(face)];
                for (int y = 0; y < nextSize; ++y) {
                    for (int x = 0; x < nextSize; ++x) {
                        for (int c = 0; c < 4; ++c) {
                            int sum = 0;
                            for (int oy = 0; oy < 2; ++oy) {
                                for (int ox = 0; ox < 2; ++ox) {
                                    const std::size_t index =
                                        (static_cast<std::size_t>(y * 2 + oy) *
                                             static_cast<std::size_t>(levelSize) +
                                         static_cast<std::size_t>(x * 2 + ox)) *
                                            4u +
                                        static_cast<std::size_t>(c);
                                    sum += source[index];
                                }
                            }
                            destination[(static_cast<std::size_t>(y) *
                                             static_cast<std::size_t>(nextSize) +
                                         static_cast<std::size_t>(x)) *
                                            4u +
                                        static_cast<std::size_t>(c)] =
                                static_cast<std::uint8_t>((sum + 2) / 4);
                        }
                    }
                }
            }
            levelFaces.swap(nextFaces);
            levelSize = nextSize;
        }
    }
    return cube;
}

IDirect3DTexture9* TextureLoader::CreateSolid(IDirect3DDevice9* device, std::uint8_t r,
                                              std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    const std::uint8_t rgba[4] = {r, g, b, a};
    IDirect3DTexture9* texture = nullptr;
    std::string error;
    if (!CreateFromRGBA(device, 1, 1, rgba, &texture, error)) {
        return nullptr;
    }
    return texture;
}

IDirect3DTexture9* TextureLoader::CreateFlatNormal(IDirect3DDevice9* device) {
    return CreateSolid(device, 128, 128, 255, 255);
}

} // namespace uipbr
