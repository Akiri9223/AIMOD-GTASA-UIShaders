UIShaders / Materials
==================

Two-level naming is mandatory:

    Materials/
      <TXD name>/
        <texture name>/
          normal.png
          roughness.png
          metallic.png
          ao.png
          material.ini   (optional)

Examples:

    Materials/
      HUD/
        radar/
          normal.png
          roughness.png
          ao.png

This means: in the runtime-loaded TXD named "HUD", the texture named
"radar" uses these three PBR maps.

Rules
-----
- The first folder name must match the real TXD name reported by CTxdStore.
- The second folder name must match the real RwTexture name in that TXD.
- Names are matched ASCII-case-insensitively on Windows.
- Do not guess names from what an icon visually represents.
- If the runtime TXD/texture name cannot be resolved, the plugin keeps the
  original UI draw. It never falls back to a different material.
- Base Color always comes from the original game TXD texture. No basecolor.png
  is required or read.
- Missing PBR maps are allowed. Their material default values are used.
- PNG is decoded by the plugin; no D3DX runtime is required.

Optional material.ini
---------------------
    [Material]
    Metallic=0.0
    Roughness=0.5
    AO=1.0
    NormalStrength=1.0
    EmissiveIntensity=1.0
    BaseColorMultiplier=1.0
    RoughnessMultiplier=1.0
    MetallicMultiplier=1.0

If a map is present, Roughness/Metallic act as the no-map defaults and the
corresponding multiplier is applied to the sampled map. If no map is present,
the scalar default is used directly.

Masked textures
---------------
Textures that use a RenderWare alpha mask (CFont font1/font2 and a few menu
assets) are deliberately left on the original path in v1. The PBR shader has
one base-color sampler and cannot reproduce an arbitrary second mask raster
without additional material data.
