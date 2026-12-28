# 截图
<img width="1920" height="1080" alt="Capturer_2026-12-25_051227_262" src="https://github.com/user-attachments/assets/95513eb4-c8f1-48b6-991d-560a738866ef" />
<img width="1920" height="1080" alt="Capturer_2026-12-25_051238_013" src="https://github.com/user-attachments/assets/1b5c4b69-bc20-46ec-a301-23ec9159a909" />
<img width="1639" height="905" alt="Capturer_2026-12-26_222544_133" src="https://github.com/user-attachments/assets/ab8b0425-c18c-4a6a-98ec-d2894a0eb2b8" />
<img width="1643" height="920" alt="Capturer_2026-12-26_222557_325" src="https://github.com/user-attachments/assets/ad38c80c-ea40-4dbf-96b3-74cb5c46c44f" />
<img width="1648" height="908" alt="Capturer_2026-12-26_222612_574" src="https://github.com/user-attachments/assets/7004a800-ac45-4baa-96d3-c967f0ac1161" />
<img width="1639" height="922" alt="Capturer_2026-12-26_222633_014" src="https://github.com/user-attachments/assets/2b6c96a0-198d-4504-96f9-61e55c2eebb4" />
<img width="1653" height="926" alt="Capturer_2026-12-26_222651_230" src="https://github.com/user-attachments/assets/e19170c3-011f-4fe2-9fb7-d82dca3299f2" />
<img width="1649" height="927" alt="Capturer_2026-12-26_222706_790" src="https://github.com/user-attachments/assets/4ac20cc5-b728-480c-8ca6-4026996e97ed" />
<img width="1644" height="921" alt="Capturer_2026-12-26_222724_479" src="https://github.com/user-attachments/assets/cd9ce42f-20d3-4e41-93fa-7fb9d27f4f8f" />
<img width="1649" height="921" alt="Capturer_2026-12-26_222739_541" src="https://github.com/user-attachments/assets/23ee40a8-b291-4146-b675-905e5d725c47" />
<img width="1650" height="921" alt="Capturer_2026-12-26_222755_879" src="https://github.com/user-attachments/assets/c5ccc2dd-18aa-4365-9c72-e98c6b554cdd" />
<img width="1648" height="926" alt="Capturer_2026-12-26_222809_929" src="https://github.com/user-attachments/assets/0a48d037-293f-428d-b203-5d7c934832b8" />


# UIShaders — GTA: San Andreas UI PBR Shader

UIShaders 是一个面向 **GTA San Andreas PC 1.0 US（32-bit / RenderWare 3.6 / Direct3D 9 / Shader Model 3.0）** 的独立 ASI 插件。

它拦截游戏原有的 UI 2D 绘制，为指定贴图增加 PBR 材质效果：Base Color、法线、粗糙度、金属度、AO、RimLight、GlowMap、Bloom、固定 Cubemap 反射，以及独立的玻璃材质和屏幕空间折射。没有配置材质的 UI 会继续走游戏原版绘制。

> ## ⚠️ 发布前必须知道的两个不稳定功能
>
> ### 1. 实时反射捕获尚未完成
>
> **`[Cubemap] EnableReflectionCapture=1` 会开启实时反射捕获。该功能尚未完成，目前打开就会导致游戏闪退，同时还可能卡死和造成建筑闪烁。**
>
> 当前默认是：
>
> ```ini
> [Cubemap]
> EnableReflectionCapture=0
> ```
>
> 请保持为 `0`。不要用实时捕获作为日常使用功能。
>
> 固定 Cubemap 反射是另一条独立路径，使用 `cubemap.png` / `glasscubemap.png`，不依赖实时捕获：
>
> ```ini
> [BasePBRMaterial]
> EnableEnvironmentReflection=1
> EnableCubemapReflection=1
>
> [GlassPBRMaterial]
> EnableEnvironmentReflection=1
> EnableCubemapReflection=1
> ```
>
> ### 2. `UseDefaultMaterial` / `UseDefaultMaterialIm2D` 可能导致 UI 渲染错误
>
> `config.ini` 中以下两个选项应保持为 `0`：
>
> ```ini
> [UI]
> UseDefaultMaterial=0
> UseDefaultMaterialIm2D=0
> ```
>
> **如果设为 `1`，可能会让没有专门材质的 UI 使用默认 PBR 参数，从而引起 UI 显示/混合错误。**
>
> 同类的 `ApplyDirect3D` / `ApplyDirectVertexBuffer` 是实验性直连 D3D9 适配路径，默认也是 `0`；不要在不了解影响的情况下同时开启。

---

## 1. 功能概览

- **基础 PBR 材质**
  - 原贴图 Base Color。
  - `normal.png` 法线、`roughness.png` 粗糙度、`metallic.png` 金属度、`ao.png` 环境遮蔽。
  - GGX NDF、Smith 几何项、Schlick Fresnel、Metallic-Roughness 工作流。
  - 太阳、点光源、车辆灯、探照灯、方向光和环境光。
  - 固定 Cubemap 环境反射。
  - `glowmap.png` 发光，以及独立 Bloom 后处理。
  - 普通 RimLight 和方向性 RimLight。
- **独立玻璃材质**
  - `glass.png`：玻璃颜色与透明度。
  - `glassmaterial.png`：R = roughness，G = metallic，B = 高光遮罩，A = 玻璃 AO。
  - `glassnormal.png`：玻璃光照法线。
  - `glasscubemap.png`：玻璃固定反射环境，与基础 `cubemap.png` 独立。
  - 屏幕空间折射：`glassrefraction.png` + `refraction_mask.png`。
  - 玻璃可以独立开启/关闭基础 PBR、环境反射和固定 Cubemap 反射。
- **Roughness 过滤**
  - `roughness.png` 和 `glassmaterial.png` 在加载时生成 CPU mip 链。
  - R 通道按 `pow(average(roughness^4), 0.25)` 过滤，其他通道使用线性盒式过滤。
  - 连续粗糙度，不使用点采样粗糙度。
  - `SpecularAAStrength` 控制屏幕空间 Specular AA 强度。
- **UI 检测与材质身份**
  - RenderWare Im2D Draw Hook。
  - TXD / `RwTexture` 名称识别。
  - 外部贴图路径、资源 Hash、内容 Hash、TxdTexture 别名和排除规则。
  - 可选 D3D9 状态监控，默认关闭，只观察、不替换原始 Draw Call。
- **运行时安全**
  - 未配置材质、TXD/纹理名无法解析、字体/alpha mask 贴图、Shader 失败、设备丢失等情况回退原版绘制。
  - D3D9 设备 Reset/Lost 时重建 Shader、纹理、状态和 Hook。
  - 日志文件：`UIShaders/UIShaders.log`。

---

## 2. 安装方法

### 2.1 前置条件

- GTA San Andreas 1.0 US，32-bit。
- Direct3D 9，Pixel Shader 3.0。
- 已安装 ASI Loader（例如 Ultimate ASI Loader / ModLoader 的 ASI 加载环境）。
- 建议先在游戏副本中测试，并备份 `gta_sa.exe`、`models/`、`data/` 和游戏目录中的 ASI/配置。

### 2.2 安装文件

把以下两个项目放到游戏根目录：

```text
GTA San Andreas/
├── UIShaders.asi
└── UIShaders/
    ├── config.ini
    ├── UI_PBR.hlsl          (参考源码；运行时使用内嵌字节码)
    ├── UI_Glass.hlsl
    ├── UI_PBR_BRDF.hlsl
    └── Materials/
        └── <TXD名>/<贴图名>/
            ├── normal.png
            ├── roughness.png
            ├── metallic.png
            ├── ao.png
            ├── glowmap.png
            ├── rimlight.png             (可选)
            ├── rim_sdf.png              (可选，方向性 Rim)
            ├── cubemap.png              (可选，基础固定反射)
            ├── glass.png                (可选，玻璃颜色)
            ├── glassmaterial.png        (可选，玻璃 R/G/B/A)
            ├── glassnormal.png          (可选，玻璃法线)
            ├── glasscubemap.png         (可选，玻璃固定反射)
            ├── glassrefraction.png      (可选，玻璃折射法线)
            ├── refraction_mask.png      (可选，折射遮罩)
            └── material.ini             (可选，材质参数)
```

如果你之前安装过旧名称版本，请先移除旧的 `UI_PBR.asi` 和 `UI_PBR/`，避免同时加载两套插件。当前版本使用 `UIShaders.asi` 和 `UIShaders/`。

启动游戏后查看：

```text
UIShaders/UIShaders.log
```

如果没有配置 `Materials/`，所有 UI 都保持原版绘制。

---

## 3. UI 贴图检测方式

### 3.1 主路径：RenderWare Im2D Hook

插件拦截：

```text
RwIm2DRenderPrimitive
RwIm2DRenderIndexedPrimitive
```

`CSprite2d` 和 `CFont::RenderFontBuffer` 等大部分原生及第三方 UI 绘制最终都会经过这条路径，因此不需要逐个 Hook 每个 UI 函数。

Im2D 路径的 Draw 被视为 **Confirmed UI**。贴图身份来自：

```text
CTxdStore 的 TXD 槽位名称
RwTexture::name
```

材质目录必须严格对应运行时实际加载的名称：

```text
UIShaders/Materials/<实际 TXD 名称>/<实际贴图名称>/
```

例如日志显示：

```text
txd=HUD name=radar
```

则材质目录为：

```text
UIShaders/Materials/HUD/radar/
```

插件**不会按模组名称、文件名或猜测用途进行模糊匹配**。如果名称无法解析，贴图直接保留原版绘制。

### 3.2 外部 UI 模组与 [Identity]

第三方 UI 模组的贴图不一定使用直观的 TXD 名。例如某个图标可能在运行时属于 `script/WEAP0`，而不是模组自己的名字。此时可以在 `material.ini` 中用 `[Identity]` 声明：

```ini
[Identity]
SourcePath=custom_hud/health_bar.dds;custom_hud/health_bar.png
ResourceHash=1122334455667788
ContentHash=0123456789ABCDEF
TxdTexture=HUD/radar;HUD/health_alt
Priority=25
Exclude=0
```

支持的匹配信息：

- `SourcePath`：外部 DDS/PNG 的来源路径，可写多个，用分号分隔。
- `ResourceHash`：源文件字节的 FNV-1a 64 哈希。
- `ContentHash`：尺寸、格式和像素内容的 FNV-1a 64 哈希。
- `TxdTexture`：`TXD/纹理` 别名。
- `Priority`：多个规则匹配时的优先级。
- `Exclude=1`：把该材质作为排除规则，不应用 PBR。

`ContentHash` 只在加载阶段尝试，默认关闭（`[UI] ContentHash=0`）；GPU-only 纹理可能没有内容 Hash。完整规则见 [docs/UI_IDENTITY.md](docs/UI_IDENTITY.md)。

### 3.3 可选 D3D9 监控

`[UI] MonitorD3D9=1` 可启用 D3D9 Draw/State 观察器。它根据以下信息评分：

- Z test / Z write 是否关闭。
- AlphaBlend 是否开启。
- 投影是否为正交。
- 顶点是否为 `XYZRHW`。
- 是否处于菜单阶段。
- 纹理身份是否匹配。
- 几何规模、自定义 Shader 惩罚、世界绘制特征等。

分类结果：

```text
Confirmed
Probable
Unknown
NonUi
```

默认配置：

```ini
[UI]
MonitorD3D9=0
MonitorHookMask=0
ApplyDirect3D=0
ApplyDirectVertexBuffer=0
UseDefaultMaterial=0
UseDefaultMaterialIm2D=0
```

D3D9 监控是纯观察模式，不会替换原始 Draw Call。只有显式启用实验性直连适配且满足严格布局/状态/材质条件时，才可能由直连路径绘制；否则原 Draw 只执行一次并回退。

### 3.4 回退规则

以下情况不会强制应用 PBR：

- 没有对应材质或身份规则。
- TXD/纹理名无法解析。
- 带 RenderWare alpha mask 的纹理，例如字体 `font1` / `font2`。
- 自定义 Vertex/Pixel Shader 或当前版本不支持的 draw 布局。
- Shader 编译/设置失败、D3D 设备丢失或材质纹理加载失败。

---

## 4. 工作方式

### 4.1 渲染流程

1. 游戏准备绘制 UI。
2. UIShaders 通过 Im2D Hook（或可选的观察器）识别 Draw。
3. 使用 TXD/纹理身份、路径 Hash、别名和优先级找到 `Materials/<TXD>/<texture>/material.ini`。
4. 如果匹配到启用 PBR 的材质：
   - 读取 `normal.png`、`roughness.png`、`metallic.png`、`ao.png`、`glowmap.png`、`cubemap.png` 等。
   - 计算直接光、环境光、环境反射、RimLight、GlowMap。
   - 使用内嵌的 ps_3_0 Shader 绘制。
5. 没有匹配或失败时回退游戏原版 UI 绘制。

### 4.2 基础 PBR

基础材质使用 `[BasePBRMaterial]`：

```ini
[BasePBRMaterial]
EnableBasePBR=1
EnableEnvironmentReflection=1
EnableCubemapReflection=1
NormalStrengthMultiplier=1.0
MetallicMultiplier=1.0
RoughnessMultiplier=1.0
AOMultiplier=1.0
ReflectionIntensityMultiplier=1.0
BrightnessMultiplier=1.0
BaseColorMultiplier=1.0
SpecularAAStrength=0.5
```

- `EnableBasePBR=0` 关闭基础 PBR 光照；玻璃仍可以独立绘制。
- `NormalStrengthMultiplier` / `MetallicMultiplier` / `RoughnessMultiplier` / `AOMultiplier` / `BrightnessMultiplier` 是倍率字段。
- `SpecularAAStrength` 默认 `0.5`，范围 `0..8`。
- `BaseColorMultiplier` 改变原贴图颜色和金属 F0，不是单纯亮度倍率。
- `BrightnessMultiplier` 是最终整体亮度倍率，并在写入 8-bit 目标前按最大通道归一化。
- `EmissiveIntensity` / `emissive.png` 已移除；发光统一使用 `glowmap.png`。

### 4.3 固定 Cubemap 与反射模式

基础 PBR 和玻璃独立选择反射方式：

```text
基础 PBR：cubemap.png
玻璃：glasscubemap.png
```

每个材质有两个开关：

```ini
[BasePBRMaterial]
EnableEnvironmentReflection=1
EnableCubemapReflection=1
```

```ini
[GlassPBRMaterial]
EnableEnvironmentReflection=1
EnableCubemapReflection=1
```

优先级：

```text
EnableEnvironmentReflection=0
→ 该材质不启用环境反射。

EnableEnvironmentReflection=1 且 EnableCubemapReflection=1
→ 优先使用固定 Cubemap（文件存在时）。

EnableEnvironmentReflection=1 且 EnableCubemapReflection=0
→ 使用实时反射，但必须先满足 [Cubemap] EnableReflectionCapture=1。
```

再次强调：`[Cubemap] EnableReflectionCapture` 默认是 `0`，实时捕获目前未完成，不要启用。固定 `cubemap.png` / `glasscubemap.png` 不依赖它。

`cubemap.png` 和 `glasscubemap.png` 支持 2:1 等距全景、横向/纵向 cross、6:1 strip；face 尺寸要求 4..1024 的 2 的幂。

### 4.4 玻璃与折射

玻璃至少需要：

```text
glass.png
glassmaterial.png
glassnormal.png
```

建议/可选：

```text
glasscubemap.png       独立固定反射
glassrefraction.png    折射法线
refraction_mask.png    独立折射遮罩
```

`glassmaterial.png` 通道：

```text
R = roughness
G = metallic
B = specular mask
A = AO
```

玻璃的 `RefractionStrengthMultiplier` 现在直接表示归一化法线后的像素幅度：

```text
偏移像素 = refractionNormal.xy × RefractionStrengthMultiplier × mask
1.0 = 最大 1 像素
0.0 = 不折射
```

旧 `RefractionStrength` 按绝对像素兼容读取；`RefractionStrengthMultiplier` 不再包含隐藏的 8 倍基准。

`[GlassPBRMaterial] RefractUI=1` 让基础 UI 贴图自身也按照玻璃折射 UV 进行采样。玻璃折射开启时，基础 PBR 的环境反射方向也会按照 `glassrefraction.png` / `refraction_mask.png` 的偏移扭曲。

玻璃与 UI 的完整渲染使用多 pass 集成：折射背景、基础 UI PBR、玻璃 Overlay。`[GlassPBRMaterial] Enabled=0` 关闭该材质的玻璃层。

### 4.5 光照

当前读取：

- GTA `CPointLights`：点光源、车辆灯、部分方向光。
- 脚本 Searchlight 与直升机探照灯。
- Timecycle 太阳/月亮颜色与强度。
- Timecycle 环境光。
- 太阳方向按游戏时钟和 weather/timecycle 重新计算。

`config.ini` 的 `[Lighting]` 中五类强度都使用倍率：

```ini
[Lighting]
PointLightsIntensityMultiplier=1.0
AmbientIntensityMultiplier=1.0
VehicleLightsIntensityMultiplier=1.0
SunDirectionalLightsIntensityMultiplier=1.0
SearchlightsIntensityMultiplier=1.0
```

另有各光源的启用开关、数量上限、车辆聚光角度和探照灯颜色等。

#### Proper Shaders 的灯光兼容性

Proper Shaders 的 deferred light 路径可能清空或替换 `CPointLights`。和 Proper Shaders 一起使用时，UIShaders 可能只能看到太阳光和环境光，点光源/聚光灯 rim 会消失。每个材质可以显式开启：

```ini
[RimLight]
SunlightRimlight=1
```

开启后太阳/月亮方向光也可以作为 rim 光源；默认是 `0`，不使用 Proper Shaders 时保持原来的点光/聚光 rim 行为。Proper Shaders 当前没有向本插件提供可枚举的局部光源数据，因此街道灯/车灯专属 rim 在 deferred 模式下仍可能不可用。

### 4.6 RimLight、GlowMap 和 Bloom

```ini
[RimLight]
Enabled=1
NormalRim=0
DirectionalRim=1
SunlightRimlight=0
```

- `NormalRim`：普通整图标 Rim。
- `DirectionalRim`：根据附近光源方向计算方向性 Rim band。
- `SunlightRimlight=1`：允许太阳/月亮方向光触发 RimLight；默认关闭。
- `glowmap.png`：RGB 同时提供发光颜色和强度，由 `[Glow]` / `[Bloom]` 控制。
- Bloom 是独立后处理 pass，会把 RimLight 和 Glow 写入 Bloom source，模糊后叠回 Backbuffer。
- GlowMap 与 RimLight 独立；关闭 Rim 不影响 GlowMap。

### 4.7 调试 ViewMode

```ini
[Debug]
ViewMode=Full
```

常用调试值：

```text
Full
Base
Normal
Reflection
AmbientLight
PBRLight / PBRLightDiffuse / PBRLightSpecular
PBRRoughness / PBRMetallic
Rim / DirectionalRim
RimMask / RimWidth / EdgeDistance / RimBand
Bloom
Refraction
GlassColor / GlassOpacity / GlassRoughness / GlassMetallic
GlassNormal / GlassReflection / GlassAmbientLight
GlassLight / GlassLightDiffuse / GlassLightSpecular
```

注意：调试视图会**屏蔽其他通道**。例如：

```ini
ViewMode=PBRLightSpecular
```

只显示直接光高光，不会显示环境反射、GlowMap、RimLight 或 Bloom。这时看不到这些效果不代表它们失效。

完整调试视图列表和说明见 [docs/TESTING.md](docs/TESTING.md)、[docs/MATERIALS.md](docs/MATERIALS.md)。

---

## 5. config.ini 重点

默认配置位于 `UIShaders/config.ini`。几个重要部分：

```ini
[General]
Enabled=1
DebugMode=0

[Cubemap]
; 未完成功能的总开关；默认必须为 0
EnableReflectionCapture=0
CaptureDistance=1.0
Resolution=256

[Lighting]
MaxPointLights=8
MaxVehicleLights=4
MaxSearchlights=2
MaxSunDirectionalLights=4
EnablePointLights=1
EnableVehicleLights=1
EnableSearchlights=1
EnableSunDirectionalLights=1
EnableAmbientLight=1
PointLightsIntensityMultiplier=1.0
AmbientIntensityMultiplier=1.0
VehicleLightsIntensityMultiplier=1.0
SunDirectionalLightsIntensityMultiplier=1.0
SearchlightsIntensityMultiplier=1.0

[UI]
MonitorD3D9=0
MonitorHookMask=0
ApplyDirect3D=0
ApplyDirectVertexBuffer=0
UseDefaultMaterial=0
UseDefaultMaterialIm2D=0
ContentHash=0
Log=0
```

- `DebugMode=1` 会输出每条 UI Draw 的识别、材质匹配、灯光和渲染统计；配合 `Log=1` / `LogTextures=1` / `LogMaterials=1` 用于排查贴图身份。
- `UseDefaultMaterial=1` 或 `UseDefaultMaterialIm2D=1` 可能让没有专门材质的 UI 走默认 PBR，**可能引起 UI 渲染错误**。默认保持 `0`。
- `MonitorD3D9=1` 是观察模式；`MonitorHookMask=0` 时不会安装额外 Hook。详见 [docs/UI_IDENTITY.md](docs/UI_IDENTITY.md)。

---

## 6. material.ini 速查

### 基础

```ini
[BasePBRMaterial]
EnableBasePBR=1
EnableEnvironmentReflection=1
EnableCubemapReflection=1
NormalStrengthMultiplier=1.0
MetallicMultiplier=1.0
RoughnessMultiplier=1.0
AOMultiplier=1.0
ReflectionIntensityMultiplier=1.0
BrightnessMultiplier=1.0
BaseColorMultiplier=1.0
SpecularAAStrength=0.5
```

### 玻璃

```ini
[GlassPBRMaterial]
Enabled=1
EnableEnvironmentReflection=1
EnableCubemapReflection=1
NormalStrengthMultiplier=1.0
RefractionStrengthMultiplier=1.0
ReflectionIntensityMultiplier=1.0
RefractUI=0
MetallicMultiplier=1.0
RoughnessMultiplier=1.0
AOMultiplier=1.0
BrightnessMultiplier=1.0
BaseColorMultiplier=1.0
SpecularAAStrength=0.5
```

旧节 `[Material]` / `[Glass]` 只在新节不存在时作为兼容别名读取。旧的总量字段（`Metallic=`、`Roughness=`、`AO=`、`Brightness=`、`EmissiveIntensity=`）已被倍率字段或移除功能替代，建议使用新写法。

完整通道、贴图、回退和字段说明见 [docs/MATERIALS.md](docs/MATERIALS.md)。

---

## 7. 当前已知问题与待改进事项

以下内容来自项目记录，未完成项可能随版本变化：

1. 可能还需要优化灯光方向检测（也可能是 UI 法向的问题）。
2. 解除更多 INI 参数的上限。
3. 增加光源大小的检测或设定功能，进而影响材质 specular 的大小。
4. 增加获取 Proper Shaders 反射和灯光信息的 API（当前版本和 Proper Shaders 一起用时，检测不到除太阳光和环境光以外的灯光，因为 Proper Shaders 清理或替换了 GTA SA 原版灯光信息）。
5. 增加单个玻璃材质折射影响整个 UI 的 pass（现在只影响它对应的 UI 图标贴图）。
6. 解决反射出的画面看起来不够密集集中的问题。
7. RimLight 特效还是有点锯齿感。
8. `Refraction` 的 debug 看不到折射结果。
9. GlowMap 的 Bloom 效果还有点问题（看起来 Bloom 效果不够强、不够好看）。
10. 添加每个贴图 `material.ini` 设定每个贴图被每种灯光的影响倍率。
11. 修复 Cubemap 实时捕捉；现在会造成游戏卡死或闪退、建筑闪烁。**未修复前请保持 `[Cubemap] EnableReflectionCapture=0`。**
12. 玻璃材质和基础 PBR 的计算一样（现在看起来相同光源和贴图环境下结果不一样），可能整个材质渲染结果也需要改进。
13. 解决粗糙度贴图低粗糙度到高粗糙度过渡区域造成高光和反射描边问题。可行方案：低 roughness BRDF 与高 roughness BRDF 分别计算后再混合。
14. 基础 PBR 的反射好像能看到边界线。
15. 现在 MOD 能识别其他 UI 模组的贴图并让 MOD 对它们起作用，但如果因为兼容问题出现显示错误，现在并不会解决。
16. 有的MOD的贴图可能还是无法识别或者MOD无法把特效应用给它们
17. 让图标无光照影响时,显示basecolor的亮度而不是因为没有光照就变黑
18. 粗糙度金属度倍率都是1.粗糙度最大,金属度最小的部位,还是能看到一点反射
19. RefractUI=0后,玻璃材质不会折射自己的图标,但依然会折射其他图标的贴图

除此之外：

- 带 RenderWare alpha mask 的纹理（字体等）会回退原版，避免破坏文字。
- 不支持 UV 子区域（Atlas 分块）材质；第一版整张贴图使用同一材质。
- 没有真实阴影、SSR、物理透明折射或 HDR 环境图。
- 车辆灯光只在进入 `CPointLights` 时读取；Corona 不会被当作真实光源。
- 32-bit 进程下较大的反射目标会占用更多显存/内存；建议使用固定 256/512 的 Cubemap。

更完整列表见 [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md)。

---

## 8. 构建与仓库结构

### 构建依赖

- Visual Studio 2022/2026、x86 工具链。
- CMake ≥ 3.20。
- [plugin-sdk](https://github.com/DK22Pac/plugin-sdk)（默认路径 `B:/plugin-sdk-master`；也可以修改 CMake 的 `PLUGIN_SDK_DIR`）。
- 32-bit `Plugin.lib`（Release）和 `Plugin_d.lib`（Debug）。
- `fxc.exe` 只在重新生成 Shader 字节码头时使用；普通构建使用已提交到 `src/generated/` 的头文件。

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 `
  -DUIPBR_BUILD_ASI=ON -DUIPBR_BUILD_TESTS=ON
cmake --build build --config Release --target UI_PBR
.\build-tests\UIPBRTests.exe
```

构建目标名仍是 `UI_PBR`，但最终输出名称是 `UIShaders.asi`，位于 `dist/UIShaders.asi`。Shader 源文件名保持为 `UI_PBR.hlsl` / `UI_Glass.hlsl`，不随 MOD 名称变化。

### 源码目录

```text
src/
  plugin/       生命周期、事件注册、帧更新
  ui/           TXD/纹理运行时注册表、Im2D Hook
  material/     两级材质目录扫描、material.ini
  graphics/     D3D9 上下文/StateBlock、PNG 纹理加载
  render/       PBR 材质缓存、常量布局、绘制
  lighting/     游戏灯光读取、筛选
  environment/  实验性实时 sphere-map 捕获（未完成）
  runtime/      UI 检测、D3D9 状态监控、纹理身份
  config/       INI 解析、配置校验
  common/       日志、路径、字符串
shaders/        UI_PBR.hlsl、UI_Glass.hlsl、UI_PBR_BRDF.hlsl
src/generated/  fxc 生成的 ps_3_0 字节抬头
tests/          主机侧单元测试
dist/           可部署的 ASI 与运行目录
docs/           设计、构建、测试、已知问题、兼容性报告
```

---

## 9. GitHub 上传清单

### 上传到 GitHub 仓库（源码）

建议上传：

```text
README.md
CMakeLists.txt
.gitignore
src/
shaders/
tests/
third_party/stb/
docs/
tools/
dist/UIShaders/            （默认 config.ini、材质说明和参考 Shader）
```

`dist/UIShaders/` 内的 `UI_PBR.hlsl`、`UI_Glass.hlsl`、`UI_PBR_BRDF.hlsl` 是参考文件，文件名沿用 Shader 名，不需要改成 `UIShaders`。

### 上传到 GitHub Release（可下载运行包）

把以下内容打成 ZIP 发布：

```text
UIShaders.asi
UIShaders/
  config.ini
  UI_PBR.hlsl
  UI_Glass.hlsl
  UI_PBR_BRDF.hlsl
  Materials/
    README.txt
```

发布包不要包含玩家自己的测试材质、日志或开发机路径。

### 不需要上传

```text
build/
build-tests/
*.pdb
*.ilk
*.exp
*.map
*.log
backup/
源代码.zip
third_party/plugin-sdk-release/   （本地大体积 SDK 构建产物，按 .gitignore 忽略）
```

`third_party/stb/` 是构建需要的源码依赖，应保留。`third_party/plugin-sdk-release/` 可以按 `.gitignore` 忽略；其他开发者按 [docs/BUILD.md](docs/BUILD.md) 自行准备 plugin-sdk。

---

## 10. 更多文档

- [设计说明](docs/DESIGN.md)
- [运行时 UI 检测与纹理身份](docs/UI_IDENTITY.md)
- [材质规范](docs/MATERIALS.md)
- [构建说明](docs/BUILD.md)
- [测试与验收清单](docs/TESTING.md)
- [Hook 地址与数据来源](docs/HOOKS_AND_DATA.md)
- [已知问题](docs/KNOWN_ISSUES.md)
- [兼容性与验证报告](docs/COMPATIBILITY_REPORT.md)
- [渲染稳定性与透明度修复报告](docs/STABILITY_FIX_REPORT.md)
- [第三方组件](docs/THIRD_PARTY.md)

## 11. 许可与风险

本项目按现状提供。修改 32-bit 游戏内存、D3D9 状态和渲染管线存在崩溃风险，请先在可回滚的游戏副本中测试。特别不要启用官方配置中默认关闭的未完成实时反射捕获。

本项目没有声称已经解决所有第三方 UI 模组兼容问题；识别到其他 UI 贴图后，显示结果仍可能因原模组的渲染方式而不同。
