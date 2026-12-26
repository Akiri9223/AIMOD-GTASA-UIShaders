# PBR 材质资源规范

## 1. 唯一允许的目录结构

```text
UIShaders/
└── Materials/
    └── [TXD名称]/
        └── [贴图名称]/
            ├── normal.png
            ├── roughness.png
            ├── metallic.png
            ├── ao.png
            ├── rimlight.png        (可选，也支持 rim.png)
            ├── rim_sdf.png         (可选，方向性 rim 的距离场；也支持 rimsdf.png)
            ├── cubemap.png         (可选，固定反射环境；存在时替代实时 skygfx sphere-map)
            ├── glassrefraction.png (可选，也支持 fallback 到 normal.png)
            ├── refraction_mask.png   (可选；缺失时使用 refraction_normal 的 alpha)
            ├── glass.png             (可选；玻璃颜色与透明度)
            ├── glassmaterial.png     (可选；玻璃 roughness/metallic/高光遮罩)
            ├── glassnormal.png       (可选；玻璃光照法线)
            ├── glowmap.png           (可选；RGB 同时控制 glow 颜色和强度)
            └── material.ini        (可选)
```

这是整个模组唯一的 PBR 材质组织规范，不存在按“用途名”或平铺文件名匹配的兼容路径。

## 2. 名称来源与匹配

- `[TXD名称]` 必须等于 **运行时 CTxdStore 槽位名**，例如 `HUD`、`fonts`、`menu`。
- `[贴图名称]` 必须等于 **该 TXD 中 `RwTexture::name`**，例如 `radar`、`health`、`siteM16`。
- 不是根据贴图看起来像什么来命名；不是从 UI 用途反推。
- 匹配在 Windows 上不区分大小写（ASCII）。
- 路径分隔符统一；首尾空白裁剪。
- 如果运行时无法解析 TXD 或纹理名：**保留原版绘制，不匹配任何其他材质**。
- 如果材质目录存在但对应贴图未在运行时出现：不会误用。

示例：

```text
Materials/
└── HUD/
    └── radar/
        ├── normal.png
        ├── roughness.png
        └── ao.png
```

含义：`HUD.txd` 的 `radar` 纹理使用 normal/roughness/ao 三张图，metallic/glowmap 使用默认值。

## 3. 固定文件名

| 文件 | 用途 | 缺失时 |
|---|---|---|
| `normal.png` | 切线空间法线（RGB） | 平面法线 `(0.5,0.5,1)` |
| `roughness.png` | R 通道粗糙度 | `[BasePBRMaterial] Roughness` / 内置默认 0.5 |
| `metallic.png` | R 通道金属度 | `[BasePBRMaterial] Metallic` / 默认值 |
| `ao.png` | R 通道环境遮蔽 | `[BasePBRMaterial] AO` / 默认值 |
| `rimlight.png` / `rim.png` | R 通道 rim 强度遮罩；黑=0，白=最大 | 未提供时，启用 rim 的材质整个图标按灯光颜色发亮 |
| `rim_sdf.png` / `rimsdf.png` | 方向性 rim 的 SDF 距离场；R 编码有符号距离 | 缺失时使用 Alpha 多方向采样兼容路径 |
| `cubemap.png` | 基础 PBR 固定环境反射；支持 2:1 全景、4:3 横向 cross、3:4 纵向 cross、6:1/1:6 strip | 缺失或加载失败时退回实时 skygfx sphere-map |
| `glasscubemap.png` | 玻璃专属固定环境反射；格式同 `cubemap.png` | 缺失或加载失败时玻璃退回实时 skygfx sphere-map；不回退到基础 `cubemap.png` |
| `glassrefraction.png` | 屏幕折射方向；RGB 法线，XY 控制偏移 | 缺失时若存在 `normal.png` 则回退使用它 |
| `refraction_mask.png` | R 通道折射覆盖强度；黑=无折射，白=最强 | 缺失时使用 `refraction_normal` 的 alpha 通道 |
| `glass.png` | RGB 玻璃颜色（sRGB 数据），A 玻璃颜色层透明度（线性）；作为独立颜色层叠加在 UI/折射背景上 | 玻璃系统禁用 |
| `glassmaterial.png` | R 粗糙度、G 金属度、B 动态高光遮罩、A 预留；线性数据 | 玻璃系统禁用 |
| `glassnormal.png` | 切线空间玻璃表面法线；独立于折射法线 | 玻璃系统禁用 |
| `glowmap.png` | RGB 作为独立 glow 发光颜色和强度；A 不参与 | glow 关闭 |

- 所有文件都是可选；允许只放 `material.ini`。
- 玻璃系统必须同时提供 `glass.png`、`glassmaterial.png`、`glassnormal.png`；缺任意一张时玻璃系统自动禁用，不会采样未绑定纹理。
- 即使三张玻璃贴图都存在，每个材质仍可用 `material.ini` 的 `[GlassPBRMaterial] Enabled=0` 单独关闭。
- 不读取 `basecolor.png`。Base Color 永远使用游戏原 TXD 纹理。
- 推荐 PNG 8-bit；`stb_image` 会转换为 RGBA8。
- Normal/Roughness/Metallic/AO 按线性数据处理，不做 sRGB 解码。
- Base Color/GlowMap 在 Shader 中按 `Gamma` 解码。

## 4. Alpha

- Base Color 的 Alpha 来自原 TXD 贴图。
- 最终 Alpha = `baseAlpha × vertexAlpha`。
- Alpha 不参与 Metallic/Roughness 计算。
- 透明区域的高光会按覆盖率衰减，避免边缘光斑。
- 带 RenderWare alpha mask 的纹理（字体）在 v1 回退原版。

## 4.1 玻璃材质

玻璃是独立于普通 UI 图案的表面：

- `glass.png RGB`：玻璃颜色贴图的 RGB，sRGB 数据，shader 中按 `Gamma` 解码。
- `glass.png A`：玻璃颜色层的线性 Alpha。0 = 该处不显示玻璃颜色，1 = 玻璃颜色完全不透明地覆盖 UI/折射背景。它不控制玻璃高光。
- `glassmaterial.png R`：粗糙度，范围会限制在 0.04..1。
- `glassmaterial.png G`：金属度；普通透明玻璃建议 0，F0 使用约 0.04，不要靠提高 metallic 伪造玻璃高光。
- `glassmaterial.png B`：动态高光遮罩。0 = 无动态高光，1 = 完整高光。
- `glassmaterial.png A`：预留，不参与计算。
- `glassnormal.png`：标准切线空间法线，按 D3D9 当前 Y 约定使用，与 `glassrefraction.png` 完全独立。

玻璃 BRDF 使用 `diffuse = 0`，复用现有 `EvaluateBRDF` 的动态太阳/点光/车灯/Searchlight/方向光数据。玻璃同时采样实时 skygfx sphere-map，固定反射使用独立的 `glasscubemap.png`（不与基础 `cubemap.png` 共用）；由 `[GlassPBRMaterial] ReflectionIntensityMultiplier` 独立控制倍率，并受玻璃自己的 `EnableEnvironmentReflection` 开关控制。玻璃折射开启时，基础 PBR 的环境反射方向也会按 `glassrefraction.png`/`refraction_mask.png` 的折射偏移一起扭曲；`[GlassPBRMaterial] RefractUI` 只控制基础 UI 贴图自身是否偏移，不影响基础反射。实现采用独立 glass pass：先绘制玻璃层（alpha = 折射遮罩），再用普通 UI PBR pass 按 BaseTexture Alpha 覆盖原 UI 图案。因此：

- 先计算折射背景并按 BaseTexture Alpha 绘制 UI PBR 图案。
- 然后把 `glass.png` 颜色按它的 Alpha 覆盖在 UI 之上：`final = lerp(uiIntegrated, glassColor, glassAlpha)`。
- 玻璃动态/环境高光与玻璃颜色层一起覆盖在 UI 之上。
- BaseTexture Alpha = 0：看到折射背景 + 玻璃颜色层（由 `glass.png` Alpha 控制）+ 玻璃高光。
- BaseTexture Alpha = 1：UI 图案正常显示；如果 `glass.png` Alpha=1，玻璃颜色层会完全覆盖该处 UI；如果 Alpha<1，则玻璃颜色与 UI 混合。
- 中间 Alpha：保持原 UI 抗锯齿/透明边缘合成。
- `glass.png` Alpha 只控制玻璃颜色层相对折射背景的透明度，不控制 UI，也不削弱玻璃高光。
- `glassrefraction.png` 的 Alpha 只参与折射强度，不再作为玻璃颜色层的透明度。
- `[GlassPBRMaterial] RefractUI=1`：该材质的玻璃折射还会偏移它自己的 UI 图标采样。偏移方向/强度来自 `glassrefraction.png`、`[GlassPBRMaterial] RefractionStrengthMultiplier` 和 `refraction_mask.png`（无独立 mask 时用法线 Alpha）。这不会对整屏其他 UI 做后处理，也不会合成多个玻璃材质的重叠折射。
- `[GlassPBRMaterial] Enabled` 是玻璃/折射的主开关：`Enabled=0` 时玻璃颜色层、玻璃高光和默认折射一起关闭。若确实需要“只折射、不显示玻璃颜色层”，可显式加入 `[Refraction] RefractionEnabled=1`；只有缺少 `[Refraction]` 设置时，折射默认跟随 `[GlassPBRMaterial] Enabled`。
- 玻璃颜色由 glass.png RGB/Alpha 控制，动态高光由 glassmaterial.B 控制，不增加 Glass Coverage 通道。

## 4.2 GlowMap

在材质目录放置：

```text
glowmap.png
```

`glowmap.png` 的 **RGB** 同时决定 glow 的颜色和强度。它不覆盖 BaseTexture，不改变 Alpha Test；发光会被 `baseAlpha × vertexAlpha` 遮罩，透明区域不会额外发光。GlowMap 与 `rimlight.png` 完全独立，因此一个材质可以同时显示普通 rim、方向性 rim 和 glow。

- `glowmap.png` 是线性发光数据，shader 会像其他材质图一样按 `Gamma` 解码。
- 当材质开启 `[GlassPBRMaterial] RefractUI=1` 时，BaseTexture 以及 normal/roughness/metallic/ao/GlowMap/rimlight/rim_sdf/glowmap 全部跟随 `materialUV`，因此 Glass 对 UI 图标的折射偏移同样作用于 glow、rim 和 Bloom source；没有开启 RefractUI 时 `materialUV == uv`。
- glow 加入主 PBR 颜色后，使用最大通道保持不变的比例做色度保持 tone mapping，高亮度时不会把彩色 glow 推成白色。
- Bloom 的 source 会同时包含 RimLight 和 Glow；即使关闭普通 rim，只要 `[Bloom] Enabled=1` 且 glow 生效，Bloom 仍会处理 glow。
- Glow 进入 Bloom source 时使用 `[Bloom] MaxIntensity` 作为满强度增益，与 RimLight 的满强度 Bloom 端点一致；Glow 不套用 Rim 的饱和度曲线，以保持 GlowMap 自身色度。
- `[Glow] Enabled=1` 但没有 `glowmap.png` 时，glow 关闭并记录 warning。
- `[Glow] Multiplier` 是最终发光倍率；`Exposure` 和 `ToneMappingExposure` 是可选高级参数。
- 时间渐变使用游戏内时钟：`StartTime → FullTime` 平滑升到最大，`FullTime → FadeStartTime` 保持最大，`FadeStartTime → EndTime` 平滑降到 0，其他时间关闭。时间窗口可以跨午夜（例如 19:00 → 20:00 → 05:00 → 06:00）。
- 如果没有写任何时间键，glow 不按时间变化，始终使用 `Multiplier`。
- 如果只写了部分时间键，缺失项使用默认值 `19/20/5/6`，并记录 warning。

## 5. `material.ini`（可选）

每个贴图目录可以放一个 `material.ini`，覆盖该材质的默认参数：

```ini
[BasePBRMaterial]
; 材质级 PBR 总开关；0 时该贴图走原版 UI 绘制。
EnableBasePBR=1
MetallicMultiplier=0.0
RoughnessMultiplier=0.5
AOMultiplier=1.0
NormalStrengthMultiplier=1.0
BaseColorMultiplier=1.0
; 最终 PBR 画面亮度倍率；应用于最终受光/反射/自发光颜色，不改变材质 Albedo 和 F0。
; 用于补偿“没有灯光时 PBR 图标比原版暗”，不同于 BaseColorMultiplier。
BrightnessMultiplier=1.0
RoughnessMultiplier=1.0
MetallicMultiplier=1.0
; 单独关闭该贴图的环境反射（固定 cubemap/实时 skygfx sphere-map）。
EnableEnvironmentReflection=1
; 基础 PBR 的环境反射强度倍率；只影响环境反射，不影响直接光高光。
ReflectionIntensityMultiplier=1.0
; 兼容别名
ReflectionEnabled=1
; 可选：该材质单独开启普通 rim（同时还需要 [RimLight] NormalRim=1）。
RimLight=0

[Bloom]
; 独立 Bloom Pass：把 RimLight 和 Glow 渲染进 Bloom source，再模糊并加法叠加。
; Radius 单位为屏幕像素。
Enabled=1
Radius=4.0
MinIntensity=0.0
MaxIntensity=1.5
IntensityCurve=2.0
; Saturation 支持 0..100；大于 1 时增强色度，不再被钳制到 1。
MinSaturation=0.2
MaxSaturation=1.0
SaturationCurve=1.0

[Glow]
; 需要同目录 glowmap.png；没有 glowmap.png 时自动关闭并记录 warning。
; RGB 同时作为发光颜色和强度；A 不参与。
Enabled=1
; 发光倍率；0 等于关闭。
Multiplier=1.0
; 可选：参考 Shader 中的 GlowExposure 和 ToneMappingExposure，默认 1.0。
Exposure=1.0
ToneMappingExposure=1.0
; 以下四项任意一项存在时启用游戏时间渐变，否则保持常亮。
; 时间使用游戏内时钟小时，范围 0..24，可跨午夜。
; 19:00 开始出现，20:00 达到 FullTime，05:00 开始变暗，06:00 完全消失。
StartTime=19.0
FullTime=20.0
FadeStartTime=5.0
EndTime=6.0

[GlassPBRMaterial]
; 独立玻璃系统开关；三张 glass 贴图必须同时存在。
Enabled=1
; 玻璃光照法线 XY 强度；0 等于使用基础平面法线。
NormalStrengthMultiplier=1.0
; 玻璃折射像素强度（替代旧全局 [Refraction] Strength × 材质倍率）。
RefractionStrengthMultiplier=1.0
; 玻璃环境反射强度倍率；与基础 PBR 共用实时 skygfx sphere-map/固定 Cubemap，但强度独立。
ReflectionIntensityMultiplier=1.0
; 可选：让该材质的玻璃折射作用于它自己的 UI 图标贴图。
; 0 = 只影响折射背景（旧行为）；1 = 图标 BaseTexture 也按 refraction_normal/mask 偏移采样。
; 该开关只影响当前材质自己的 UI quad，不改变其他 UI 的绘制；多个玻璃材质重叠时暂不合成。
RefractUI=0

[RimLight]
; 该贴图独立的 rim 总开关。
Enabled=1
; 普通整图标 rim 与方向性 rim 可以单独开关。
NormalRim=0
DirectionalRim=0
; 普通 rim 的强度。
Intensity=1.0
; 预留的 Fresnel/方向性 rim 指数。
Exponent=2.0
; 方向性 rim：宽度单位为原始 UI 绘制的屏幕像素。
MinWidth=1.0
MaxWidth=8.0
WidthCurve=2.0
MinIntensity=0.0
MaxIntensity=1.0
IntensityCurve=2.0
; Rim 方向的饱和度同样支持 0..100。
MinSaturation=0.2
MaxSaturation=1.0
SaturationCurve=2.0
; rim_sdf.png 的编码范围，单位为原贴图像素。
SDFRange=32.0
```

兼容性：旧材质级 `[Refraction] Enabled` 仍兼容；旧的 `[GlassPBRMaterial] RefractionStrength` 和新的 `RefractionStrengthMultiplier` 都直接按像素幅度读取（0..64），`1.0 = 1 像素`，不再有隐藏的 8 倍基准。`config.ini` 中的全局 `[General] EnableBasePBR/EnableEnvironmentReflection`、`[RimLight]`、`[Bloom]`、`[Refraction]`、`[DefaultMaterial]` 已全部移除。

方向性 rim 的规则：

- 用原贴图 Alpha 的轮廓估算每个位置的边缘法线；
- 将最近灯光方向投影到 UI 平面；
- 轮廓越正对灯光，宽度越接近 `MaxWidth`、亮度和饱和度越接近最大值；
- 越背对灯光，宽度越接近 `MinWidth`、亮度和饱和度越接近最小值；
- `WidthCurve` / `IntensityCurve` / `SaturationCurve` 越大，变化越集中在正对灯光的一侧；
- 宽度是屏幕像素，因此 `MaxWidth` 不应大于图标本身的半径；
- 不需要 `rimlight.png` 也能启用方向性 rim；`rimlight.png`/`rim.png` 仍会作为强度遮罩同时影响普通和方向性 rim；
- 没有 Alpha 轮廓（整张 Alpha 都是 1）的贴图不会产生方向性边缘；这种情况可以使用普通 rim。

规则：

- `Metallic`、`Roughness`、`AO` 是**没有对应贴图时**使用的默认值。
- 有贴图时：
  - `roughness = texture.r × RoughnessMultiplier`
  - `metallic = texture.r × MetallicMultiplier`
- `NormalStrength`：法线 XY 扰动倍率；0 等于平面法线。
- `BaseColorMultiplier`：原贴图 Base Color 倍率，发生在光照和 F0 计算之前。它也会影响 metallic 材质的 F0；MetallicMultiplier=1 时把它调到 3 会显著改变反射颜色。
- `BrightnessMultiplier`：最终 PBR 输出亮度倍率，在所有直接光、环境、反射、Rim、GlowMap 计算后应用。它不改变 Albedo、Metallic、F0、Roughness 或光照比例，适合补偿无光场景下图标偏暗。下限 0，上限不再限制（float 可表示范围）。最终颜色在写入 8-bit 目标前会按最大通道归一化，因此高亮度下保留色相而不是逐通道截断成白色；最大通道达到 1 后，再提高 Brightness 只会在已有色相内达到满亮度，不会产生更多 HDR 亮度。
- `BaseColorMultiplier` 不是纯亮度控制；如果只需要整体提亮而不改变材质参数，请优先使用 `Brightness`。
- 所有值做范围检查；非法值警告并回退。

## 6. 通道约定

- Normal：+X 切线、+Y 副切线、+Z 朝向观察者；默认 DirectX 风格（Y 向上）。如果素材是 OpenGL 绿色向下，需要自行翻转 G 通道。
- Roughness/Metallic/AO：读取 `.r`。灰度图可直接使用。
- GlowMap：RGB。
- RimLight 遮罩：读取 `.r`。黑色像素 rim=0，白色像素 rim=最大；没有该贴图时整个图标都使用 rim。
- Rim SDF：可选 `rim_sdf.png`/`rimsdf.png`。R 通道按 `0.5 + signedDistance / (2 * SDFRange)` 编码，内部为正、外部为负，距离单位是原贴图像素。存在 SDF 时，方向性 rim 不再做 16 方向 Alpha 估算，而是用 SDF 距离和屏幕空间梯度计算连续法线、动态宽度和抗锯齿边缘。没有 SDF 时仍使用 Alpha 兼容路径。可用 `tools/generate_rim_sdf.py` 从图标的 Alpha 图生成。
- 普通 Rim：整图标按附近灯光颜色/距离发亮，强度由 `Intensity` 控制。
- 方向性 Rim：按 Alpha 轮廓、灯光方向和 `MinWidth/MaxWidth` 构造边缘带，亮度、饱和度分别走独立曲线；当前使用 Alpha 多方向采样近似，不是离屏 SDF 贴图。
- 环境调试：`ViewMode=CubeRaw` 以 LOD0 显示固定 Cubemap 或实时 skygfx sphere-map 原始采样，`ReflectionDir` 显示反射方向，`RayDir` 显示屏幕射线，`BaseNormal` 显示基础法线；用于区分 Cubemap 数据、反射方向和屏幕射线问题。
- 固定反射：材质 `[BasePBRMaterial] EnableEnvironmentReflection=1`（或兼容的 `ReflectionEnabled=1`）且 `EnableCubemapReflection=1` 时，如果目录存在 `cubemap.png`，Specular 环境反射使用固定 cubemap；`EnableCubemapReflection=0` 时使用实时反射（需 `[Cubemap] EnableReflectionCapture=1`）。玻璃使用同样的两个开关和独立的 `glasscubemap.png`。总开关关闭时不会触发实时捕获，但仍可使用固定 cubemap。可支持 2:1 equirectangular、4:3 横向 cross、3:4 纵向 cross、6:1/1:6 strip，face 顺序为 `+X, -X, +Y, -Y, +Z, -Z`。横向 cross 的标准布局为：上排 `[ ][+Y][ ][ ]`，中排 `[-X][+Z][+X][-Z]`，下排 `[ ][-Y][ ][ ]`；纵向 cross 为 `[ ][+Y][ ] / [-X][+Z][+X] / [ ][-Y][ ] / [ ][-Z][ ]`。face 尺寸必须是 4..1024 的 2 的幂。PNG 会生成 box mip 链用于 roughness 采样。固定 cubemap 只替换 Specular 环境；Diffuse 仍优先使用实时 SH，没有实时环境时退回普通环境光。
- Bloom 亮度与色度：Bloom 源在线性空间计算，输出到 A8R8G8B8 前会按最大通道归一化，避免高亮时每通道独立饱和把彩色光环变成纯白。`MaxSaturation` 允许 0..100；若原始灯光本身是纯白，饱和度无法凭空产生色相。若 Bloom 叠加在已经很亮的白色背景上，最终加法混合仍可能让 Backbuffer 单通道饱和，这是加法混合的固有限制。
- Bloom：这是独立的后处理 pass，不是 UI 本身的颜色变化。Bloom source 包含 RimLight：开启方向性 Rim 时使用方向性 Rim band，开启普通整图标 Rim 时使用普通 Rim；普通 Rim 没有 edge facing，所以使用 Bloom 的 `MaxIntensity` / `MaxSaturation` 端点。两者都开启时都会进入 Bloom source。来源里不包含 Base UI、GlowMap、Refraction 或普通 UI 区域。source 以全屏 RT 渲染，再用水平/垂直 9-tap Gaussian 模糊，最后以 Additive 方式叠回 Backbuffer。每个材质可以单独关闭 `Enabled=0`；`Min/MaxIntensity`、`IntensityCurve`、`Min/MaxSaturation`、`SaturationCurve` 使用当前边缘方向与灯光方向的 `facing` 计算，数值越大方向性越强；`Radius` 控制模糊宽度。
- Refraction：`glassrefraction.png` 的 XY 决定屏幕 UV 偏移；`refraction_mask.png` 或法线 Alpha 决定覆盖强度。有独立 `refraction_mask.png` 时遮罩保持独立；没有独立遮罩时，不透明/半透明区域会限制在基础 Alpha 内，避免边缘漏出折射，但基础 Alpha 为 0、法线遮罩为 1 的空心区域仍可折射。每次折射绘制前会捕获当前 Backbuffer（包含已绘制 UI），再与该背景预合成，输出 Alpha=1 时也不会丢失边缘抗锯齿。折射像素强度由材质 `[GlassPBRMaterial] RefractionStrengthMultiplier` 控制；`config.ini` 不再有全局 `[Refraction]`。

## 6.1 纹理身份规则 `[Identity]`

纹理身份不必来自 TXD。任何材质目录都可以在 `material.ini` 增加：

```ini
[Identity]
; 多个值用 ';' 或 '|' 分隔
SourcePath=custom_hud/health_bar.dds;custom_hud/health_bar.png
SourcePathPrefix=modloader/6hud/assets/
ResourceHash=1122334455667788
ContentHash=0123456789ABCDEF
TxdTexture=HUD/radar;HUD/health_alt
Priority=25
Exclude=0
```

- `SourcePath`：外部资源文件路径，按 `/` 规范化和 ASCII 小写匹配。
- `SourcePathPrefix`：目录前缀规则；自动规范化为 `/` 结尾，匹配该目录下所有 SourcePath。多个值用 `;` 或 `|` 分隔。
- `ResourceHash`：文件字节 FNV-1a 64，64 位十六进制。
- `ContentHash`：解码后像素内容 FNV-1a 64，64 位十六进制。
- `TxdTexture`：额外的 `txd/texture` 别名。
- `Priority`：材质优先级修正值，-1000..1000。
- `Exclude=1`：这个材质的所有身份键都作为排除规则。

默认匹配优先级：`TXD+名称 1000` > `ResourceHash 900` > `SourcePath 800` > `ContentHash 700` > `SourcePathPrefix 600`；`Priority` 加到对应基础优先级上。多个外部路径或 Hash 可以指向同一套 PBR 文件。`SourcePathPrefix` 用于让一个材质目录覆盖某目录下的所有外部 UI 资源，适合 6hud 这类多图标模组。

外部/哈希资源仍沿用现有两段目录结构，把身份写在 `material.ini` 中，例如：

```text
Materials/
  External/
    HealthBar/
      normal.png
      roughness.png
      material.ini     ; [Identity] SourcePath=custom_hud/health_bar.dds
  Hash/
    A1B2C3D4/
      normal.png
      material.ini     ; [Identity] ContentHash=A1B2C3D4...
```

更完整的检测、身份、D3DX、D3D9 监控和日志说明见 [UI_IDENTITY.md](UI_IDENTITY.md)。

## 7. Atlas / UV 子区域

v1 只支持**整张纹理一个材质**。同一 TXD 贴图内的多个图标区域不能配置不同材质。

未来扩展建议：

- 在 `material.ini` 中加入 UV 区域列表；
- 或使用 `MaterialRegions` 子目录；
- Hook 入口已经拿到每次 Draw 的 UV，可在 PBR 渲染前按 UV 包围盒匹配子材质，而不改绘制路径。

## 8. 运行时名称排查

如果材质没有生效：

1. 打开 `UIShaders/UIShaders.log`；
2. 搜索 `TXD runtime cache`、`material scan`；
3. 确认 `Materials/<TXD>/<texture>` 的目录名与游戏实际加载名一致；**一级目录必须使用日志中的 `identity.txd`，不是模组目录名或模组名称**。例如 sleek UI 的图标可能加载在 `script` TXD 下，而不是 `sleek` 或 `slkwp` 下；此时应使用 `Materials/script/WEAP0/`，或在 `[Identity]` 中声明 `TxdTexture=script/WEAP0`。
4. 查看 `UI2D` 日志中的 `identity.txd` / `identity.name`；若与材质目录不一致，说明是路径问题，不是 PBR Shader 问题；
5. 文本类（font）纹理目前因 mask 回退，不会进入 PBR；
6. 若日志显示 `TXD hooks: FAILED`，说明早期资源名注册失败，需要检查 ASI Loader/插件加载时机。

## 9. 反例（不会生效）

```text
Materials/radar/normal.png              ; 缺少 TXD 一级目录
Materials/HUD/radar/basecolor.png       ; 不读取 Base Color
Materials/HUD/radar/Normal.png          ; 文件名大小写可被 Windows 兼容，但推荐固定小写
Materials/HUD/radar/normal.jpg          ; 只读取 .png
Materials/HUD/weapon_icon/normal.png    ; 除非实际纹理名就是 weapon_icon
```
