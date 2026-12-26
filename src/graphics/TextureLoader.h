#pragma once

#include <d3d9.h>
#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <string>

namespace uipbr {

class TextureLoader {
public:
    static IDirect3DTexture9* LoadPng(IDirect3DDevice9* device,
                                     const std::filesystem::path& path, std::string& error);

    // Loads a roughness PNG and builds a CPU mip chain. The R channel is
    // filtered in the GGX alpha/specular-power domain using
    // pow(average(roughness^4), 0.25) per mip step. Other channels use a linear
    // box filter. Level 0 is the original data.
    static IDirect3DTexture9* LoadPngRoughness(IDirect3DDevice9* device,
                                               const std::filesystem::path& path,
                                               std::string& error);

    // Loads cubemap.png as a fixed reflection environment. Supported layouts:
    // 2:1 equirectangular, 4:3 horizontal cross, 3:4 vertical cross, 6:1
    // horizontal strip, 1:6 vertical strip. Face order is +X,-X,+Y,-Y,+Z,-Z.
    static IDirect3DCubeTexture9* LoadCubemapPng(IDirect3DDevice9* device,
                                                 const std::filesystem::path& path,
                                                 int& mipCount, std::string& error);

    static IDirect3DTexture9* CreateSolid(IDirect3DDevice9* device, std::uint8_t r,
                                          std::uint8_t g, std::uint8_t b, std::uint8_t a);

    static IDirect3DTexture9* CreateFlatNormal(IDirect3DDevice9* device);

    static bool ReadFileBytes(const std::filesystem::path& path, std::string& out,
                              std::string& error);
};

} // namespace uipbr
