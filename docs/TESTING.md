# 测试与验收清单

> 当前环境没有可运行的 GTA SA 安装，因此以下“实机”项目尚未执行。仓库内的编译和单元测试已完成。请按本清单在干净的游戏副本中逐项验收。

## 0. 测试前准备

1. 使用 **GTA SA 1.0 US** 原始可执行文件（非 Steam 新版、非 Definitive）。
2. 安装 ASI Loader。
3. 备份 `gta_sa.exe`、`models/`、`data/` 和 `UIShaders/`。
4. 将 `dist/UIShaders.asi`、`dist/UIShaders/` 放入游戏根目录。
5. 首次启动后检查 `UIShaders/UIShaders.log`：
   - `TXD hooks: OK`
   - `D3D9 device ready`
   - `PBR renderer initialized`
   - `material scan: ...`
   - `TXD runtime cache: ...`

## 1. 阶段一：UI Draw Hook / 无 PBR 回归

目标：未配置材质时，原版 UI 完全不变。

测试：

- 删除/重命名 `UIShaders/Materials`，启动游戏。
- 进入主菜单、暂停菜单、设置菜单。
- 进入游戏，观察 HUD、Radar、通缉星、金钱、武器图标、字幕、帮助框、过场字幕。
- 切换分辨率/窗口模式。
- Alt-Tab、最小化、恢复。
- 读取存档、死亡/被捕、切换武器、开车。

验收：

- HUD/菜单/字体/Radar 全部正常。
- 无 UI 消失、错位、闪烁、黑边、Alpha 破坏。
- 日志中 `pbrDraws=0`，`fallbackNoMat` 持续增长是正常的。

## 2. 阶段二：基础 PBR 材质

准备一个测试材质。先确认日志中的真实 TXD/纹理名。例如雷达贴图：

```text
UIShaders/Materials/HUD/radar/
  normal.png
  roughness.png
  metallic.png
  ao.png
  material.ini
```

`material.ini`：

```ini
[BasePBRMaterial]
MetallicMultiplier=0.0
RoughnessMultiplier=0.5
AOMultiplier=1.0
NormalStrengthMultiplier=1.0
BaseColorMultiplier=1.0
```

测试：

- 只放 `normal.png`：局部光照/反射应随法线变化。
- 改 `RoughnessMultiplier=0.05`：环境反射应更清晰；`0.95` 应更模糊。
- 改 `MetallicMultiplier=0/1`：金属应更多保留环境颜色，非金属更保留 Base Color。
- 改 `NormalStrengthMultiplier=0`：回到平面法线。
- 改 `BaseColorMultiplier=0.5`：颜色变暗。
- 检查透明 PNG 边缘：不应出现明显黑边。
- 检查带顶点色 tint 的 HUD（生命/护甲条）：颜色 tint 必须保留。

验收：

- 不同贴图可使用不同材质。
- Roughness/Metallic/Normal/GlowMap 参数有可见、方向正确的变化。
- Alpha、顶点色、混合、绘制顺序不变。
- 未配置纹理保持原版。

## 2.1 阶段二：运行时 UI 检测 / 纹理身份 / 身份材质

先启动游戏一次生成默认 `[UI]` 配置，然后测试：

1. 原版 HUD TXD：Im2D 确认、TXD+名称匹配、PBR 正常。
2. 修改 TXD 名称的 HUD：在 `[Identity] TxdTexture` 或 `SourcePath` 声明别名后应匹配。
3. TXD 内改纹理名：同上。
4. 外部 PNG：通过 `RwTextureRead` 或 `RwTextureCreate` 注册，使用 `[Identity] SourcePath` 匹配。
5. 外部 DDS：`RwD3D9DDSTextureRead` 或 D3DX `FromFileA/W` 路径记录；使用 `SourcePath` 或 `ResourceHash` 匹配。
6. D3D9 `CreateTexture` 创建的纹理：`MonitorD3D9=1` 时注册；无文件路径时通常没有 ContentHash，可用 TXD/名称、D3DX 路径或手动 `ResourceHash` 匹配。该路径只做身份记录，不会替换原始 draw。
7. 不经过原版 HUD、但走 RenderWare Im2D 的自定义 UI：应显示为 Confirmed Im2D。
8. 使用自定义 VS/PS 的 UI：只在 `[UI] Log=1` 下记录，不应被强制替换 PBR；日志应包含 `customShader=1 applied=0`。
8.1 `DrawPrimitiveUP`/`DrawIndexedPrimitiveUP`，FVF `XYZRHW + DIFFUSE + TEXn`（n>=1）或 Vertex Declaration 匹配 `POSITIONT + DIFFUSE + TEXCOORD0`、stride 至少满足布局、无 VS/PS、单纹理且材质匹配：`ApplyDirect3D=1` 时应出现 `applied=1 result=direct-fixed-function-adapter`；`ApplyDirect3D=0` 时应保留原绘制。
8.2 增加额外纹理 stage、自定义 shader、不同 Vertex Declaration 或 stride：必须保留原绘制并记录回退原因；不得重复绘制、黑屏或破坏 3D 场景。
8.3 StateBlock 测试：游戏使用状态块切换 FVF、纹理、stream、索引或 shader 后，后续 UI 的日志状态应随之更新；PBR 自身 StateGuard 不得触发递归刷新。若 `MonitorHookMask=0x7FFFF` 出现异常，先降到 `0x3FFFF` 隔离 SetSamplerState/StateBlock 路径。
8.4 Im2D 默认材质测试：设置 `UseDefaultMaterialIm2D=1` 后，无显式材质的非 mask RenderWare Im2D HUD 应出现 `UI2D ... material=__default__ key=__default__` 且 `applied=1`；mask 纹理、菜单/暂停和已有材质规则行为不变。该选项默认关闭。
8.5 RenderTarget 安全测试：先看 `UIDraw ... rt=backbuffer/offscreen/none mrt=0/1`。设置 `RequireBackbufferForDirect=1` 后，`rt=offscreen` 或 `mrt=1` 必须回退原始 Draw 并出现 `reject=render-target` 或 `reject=mrt`；主 BackBuffer 上的 6hud 仍应 `applied=1`。
8.6 Phase 6 测试：启用 `ApplyDirectVertexBuffer=1`，使用 `DrawPrimitive`/`DrawIndexedPrimitive`、stream 0、至少 28 字节 UI 布局（padding 会压缩）、16/32 位索引、TriangleList/Strip/Fan、CPU 可 Lock 的固定功能 UI。成功时日志应为 `draw=vb` 或 `draw=indexed-vb`、`applied=1`；Strip/Fan 会被展开为 TriangleList；32 位索引若相对索引超过 65535 或 Lock 失败、范围越界、多 stream/Line/Point/不兼容顶点布局，必须 `applied=0` 并保留原始 Draw。`DrawIndexedPrimitiveUP` 支持 minVertexIndex；索引会转为 minVertexIndex 相对值，越界即回退。
9. 世界纹理：不应有匹配材质；高置信度检测应为 NonUi 或 Unknown，不能大规模变成 Probable/Confirmed。
10. 粒子/屏幕空间效果：同上；只有显式 RenderWare Im2D 且材质身份匹配才允许应用 PBR，D3D9 monitor 不得替换。

开启调试：

```ini
[UI]
Log=1
LogConfirmed=1
LogProbable=1
LogUnknown=0
LogNonUI=0
LogTextures=1
LogMaterials=1
```

检查日志中：

- `UI2D`：Im2D 确认 draw。
- `UIDraw`：Direct D3D9 draw。`draw=up/indexed-up/vb`、`stride=`、`decl=`、`declLayout=` 用于判断是否具备直连适配条件。`applied=0` 表示未替换并保留原始 Draw；`applied=1` 仅在 `ApplyDirect3D=1` 且严格匹配时出现。
- `identity=`：pointer/generation/路径/TXD/名称/尺寸/格式/Hash。
- `material=`：匹配目录与身份规则。

验证 `[Identity]`：

- `SourcePath` 使用不同路径大小写/反斜杠，仍匹配。
- `ResourceHash` / `ContentHash` 匹配对应材质。
- `Exclude=1` 后该键不再返回材质。
- `Priority` 更高者覆盖较低者。
- `Log=0` 时不产生逐 Draw 日志。

验证性能：

- 打开 `DebugMode` 查看 `uiDraws/confirmed/probable/unknown/nonUi`。
- 纹理 ContentHash 只应在首次解析时执行；不要出现每帧锁定纹理。
- 关闭 `MonitorD3D9=0` 后，D3D9 直接绘制检测与 D3D 纹理创建跟踪停止，Im2D 路径仍保持。
- 关闭 `TextureIdentity=0` 后，Im2D 只使用旧 TXD 名称路径。

### 2.1.1 安全回归矩阵（必须按顺序执行）

测试 A：完全关闭新增监控

```ini
[UI]
MonitorD3D9=0
ApplyDirect3D=0
TextureIdentity=0
ContentHash=0
```

要求：能进入主菜单、开始新游戏、正常操作 CJ，原版 Im2D PBR 行为不受影响，无黑屏卡死。

测试 B：仅启用 Texture Identity

```ini
[UI]
MonitorD3D9=0
ApplyDirect3D=0
TextureIdentity=1
ContentHash=0
```

要求：正常进入游戏；TXD 加载正常；TXD/纹理名称可以记录；无崩溃。

测试 C：启用 Content Hash

```ini
[UI]
MonitorD3D9=0
ApplyDirect3D=0
TextureIdentity=1
ContentHash=1
```

要求：没有越界读写或卡死；Raster/D3D Lock 成对释放；不出现渲染线程长时间阻塞。ContentHash 只在文件加载 Hook 中尝试，不能在 Draw/resolve 时触发。

测试 D：仅 D3D9 观察监控

```ini
[UI]
MonitorD3D9=1
MonitorHookMask=0xFFFF
ApplyDirect3D=0
TextureIdentity=1
ContentHash=0
Log=1
LogConfirmed=1
LogProbable=1
LogUnknown=0
LogNonUi=0
LogTextures=1
```

要求：正常显示主菜单、开始游戏、操作 CJ；日志出现 `UIDraw ... applied=0`；日志不能出现任何 direct D3D PBR 应用；原始 Draw 只执行一次；其他 ASI 不受影响。

### 2.1.2 MonitorHookMask 逐位隔离

默认 `MonitorHookMask=0`。此时 `MonitorD3D9=1` 不安装任何 D3D9 Hook，应先确认该基线正常。

测试 B0：Monitor 开启但无 Hook

```ini
[UI]
MonitorD3D9=1
MonitorHookMask=0
ApplyDirect3D=0
TextureIdentity=1
ContentHash=0
Log=1
```

日志应包含：

```text
D3D9 UI monitor enabled with no hooks (MonitorHookMask=0x0000)
```

测试 C0：仅 SetTexture

```ini
[UI]
MonitorD3D9=1
MonitorHookMask=16
ApplyDirect3D=0
Log=1
```

测试 D0：仅 DrawPrimitive

```ini
[UI]
MonitorD3D9=1
MonitorHookMask=128
ApplyDirect3D=0
Log=1
```

测试 E0：逐位增加

每次只增加一个位，记录是否卡死或崩溃。建议顺序：

```text
16  SetTexture
128 DrawPrimitive
256 DrawIndexedPrimitive
512 DrawPrimitiveUP
1024 DrawIndexedPrimitiveUP
8   SetRenderState
32  SetTextureStageState
4   SetViewport
2   SetTransform
64  SetScissorRect
2048 SetFVF
4096 SetVertexShader
8192 SetStreamSource
16384 SetIndices
32768 SetPixelShader
1   CreateTexture
```

每个 Hook 安装时日志会记录 hook 名称、vtable slot 和 target 地址；失败时全部回滚。

测试 F：完整 Monitor

```ini
[UI]
MonitorD3D9=1
MonitorHookMask=0xFFFF
```

只有逐位测试通过后，再测试完整 Hook 集合、主菜单、开始游戏、操作 CJ、暂停菜单、Alt-Tab、设备 Reset 和其他 ASI 共存。

测试 E：长时间稳定性

反复退出/重新进入游戏、切换菜单、Alt+Tab、设备 Reset、不同分辨率、大量 HUD 纹理和多个 UI 模组。不能只以成功进入一次游戏作为通过标准。

诊断规则：

- 测试 D 失败但测试 A/B 成功：优先检查 D3D9 Hook 安装、设备匹配、COM 状态缓存或其他 ASI 的 Hook 链。
- 测试 B 失败：优先检查 `TextureIdentity` 的 RenderWare Hook/生命周期，而非 D3D9 Monitor。
- 测试 C 失败：优先检查 Raster/D3D9 格式判断、Lock/Unlock 和 Hash 锁外执行。
- 任何阶段失败都应保留 `UIShaders.log`；日志格式见 `[UI] Log*` 配置。

## 3. 阶段三：实时 skygfx 反射

实时反射以 skygfx Env vehicle pipeline 为准：单张 2D sphere-map，不是六面 Cubemap。固定 `cubemap.png` 路径保留且优先级更高。

测试：

- 使用一个**没有 `cubemap.png`** 且 `[BasePBRMaterial] EnableEnvironmentReflection=1` 的材质，白天/夜晚/雨天/隧道分别观察反射。
- 对着天空、建筑、树木转动相机，检查 sphere-map 反射随视角变化。
- 确认实时捕获已启用：日志应有 `realtime reflection capture enabled` 和 `first skygfx reflection capture ...`；不应当再出现旧的 `first cubemap face` / `cubemap updated` 日志。
- 改 `Resolution=64/128/256/512/1024/2048`，检查画面与显存/性能。
- 改 `CaptureDistance=0.5/1.0/2.0/5.0`，确认远裁剪/捕获球半径比变化，旧值范围 0.1..10。
- 全部材质使用固定 `cubemap.png` 或关闭环境反射时，日志应显示 `realtime reflection capture not needed`，确认没有额外实时世界 pass。
- 检查人物/车辆被排除在实时反射世界 pass 之外（当前实现与 skygfx Env 的 build-only 反射场景一致；仍需确认游戏内观感）。
- 检查捕获期间没有旧版六面 CPU 回读卡顿；实时目标不应有 `RwRasterLock` 回读。
- Alt-Tab/分辨率切换/设备 Reset 后仍能更新。
- 固定 `cubemap.png` 材质与实时材质共存时，固定 Cubemap 的反射结果不变。

验收：

- 实时反射内容来自当前游戏相机，反射可随视角更新。
- 单张 2D sphere-map 无六面接缝，不存在旧六面捕获路径。
- `Resolution`/`CaptureDistance` 可从 INI 改变。
- 固定 Cubemap 与材质级 `EnableEnvironmentReflection` 正常。
- 实时捕获失败时保持上一次纹理或回退环境光，不崩溃。

如果实时捕获失败：

- 查看日志 `skygfx reflection capture failed: ...`；
- 若提示 `another RenderWare camera is active`，说明捕获时机与游戏相机冲突，需要继续调整触发点；
- 若只有固定 `cubemap.png` 材质，日志显示 `realtime reflection capture not needed` 属于正常行为，不表示失败。

## 4. 阶段四：动态灯光

测试：

- 夜间站在路灯/霓虹灯附近，观察 UI 的点光影响。
- 开车打开前灯，观察车辆灯光（仅当游戏把其放入 `CPointLights` 时）。
- 脚本 Searchlight（如直升机/探照灯任务）照射 UI。
- 白天/黄昏/夜晚太阳角度和颜色变化。
- 改 `PointLightsIntensityMultiplier` / `VehicleLightsIntensity` / `SearchlightsIntensity` / `SunDirectionalLightsIntensity` / `AmbientIntensity` 为 0/1/4。
- 改 `MaxPointLights` / `MaxVehicleLights` / `MaxSearchlights` / `MaxSunDirectionalLights` 为 0/2/4。
- 改 `EnablePointLights` / `EnableVehicleLights` / `EnableSearchlights` / `EnableSunDirectionalLights` / `EnableAmbientLight` 为 0。
- 观察灯光数量变化、场景切换、传送、切车时是否崩溃。

验收：

- 点光、车辆灯、Searchlight、太阳与环境光均能影响 UI，且关闭某类预算后该类不再贡献。
- 颜色/强度变化可见。
- 超预算不崩溃，保留影响最大的灯。
- 关闭某类灯光后确实不再贡献。

注意：

- Searchlight 的颜色/强度是 INI 近似，不是原生字段。
- Corona 不是光源；插件不会把所有 Corona 当作点光。
- 如果车辆灯没有进入 `CPointLights`，当前版本不会凭空创建它们；日志/文档会说明这个限制。

## 4.1 阶段五：独立玻璃材质

准备 `glass.png`、`glassmaterial.png`、`glassnormal.png` 和 `material.ini`，并确保：
`[GlassPBRMaterial] Enabled=1`、`RefractionStrengthMultiplier` 可用，且有 `glassrefraction.png`、`refraction_mask.png`、场景颜色捕获有效（旧 `[Refraction] Enabled` 仍兼容）。

- **A BaseTexture Alpha=0**：基础图案完全透明；应看到折射背景、玻璃 tint 和动态镜面高光。用 `ViewMode=GlassLightSpecular` 确认高光存在。
- **B glass.png Alpha=0**：不应看到玻璃 tint 对背景的遮挡；但 `GlassLightSpecular` 仍应有高光。
- **C glass.png Alpha=1**：玻璃 tint 完整影响折射背景；高光仍正常。
- **D glassmaterial.B=0**：折射和 tint 正常，动态玻璃高光消失。
- **E Roughness 低/中/高**：高光形状由锐变宽、模糊程度增加；检查玻璃法线强度。
- **F 不加载任何 glass 贴图**：现有 UI PBR、折射、Rim、Bloom 保持原样；日志应显示 glass=0。
- **玻璃环境反射**：设置 `[GlassPBRMaterial] ReflectionIntensity` 和材质 `EnableEnvironmentReflection`，用 `ViewMode=GlassReflection` 确认玻璃采样的是与基础 PBR 相同的实时/固定 Cubemap；调整基础 PBR 的 `[BasePBRMaterial] ReflectionIntensity`，基础层变化而玻璃层不变；调整玻璃 `ReflectionIntensity`，只有玻璃层变化。
- **亮度倍率**：设置 `[BasePBRMaterial] BrightnessMultiplier=1.5` 或 `5.0`，无光场景图标应整体提亮，同时 Metallic/Roughness/F0/反射关系不变；走到黄光下时黄色应保持黄色，不应因亮度提高到 5 而变白/去饱和。对比 `BaseColorMultiplier=1.5`，后者会改变材质 Albedo 和 metallic F0，不应作为纯亮度控制。
- **Glass-UI 集成合成**：
  - BaseTexture Alpha=1：UI 图案正常显示；若 glass.png Alpha<1，玻璃颜色层与 UI 混合，若 Alpha=1，玻璃颜色层覆盖 UI。
  - BaseTexture Alpha=0：UI 图案不显示，看到折射背景 + 由 glass.png Alpha 控制的玻璃颜色层 + 玻璃高光。
  - 半透明边缘不应出现锯齿状透明带。
  - `glassrefraction.png` Alpha 只改变折射扰动，不应改变 glass.png 控制的玻璃颜色透明度。
  - 玻璃动态/环境高光可叠加在 UI 图案上，不受 BaseTexture Alpha 或 glass.png Alpha 削弱。
  - `[GlassPBRMaterial] Enabled=0` 或缺少 glass 贴图时，保持原 UI PBR 与折射行为。
  - `RefractionStrengthMultiplier=0` 时，折射背景等于场景，但玻璃颜色层/高光仍正常。
  - glass.png 完全不透明时，玻璃颜色层应完全不透明地覆盖 UI，而不是乘法 Tint。
  - `[GlassPBRMaterial] RefractUI=1`：该材质自己的 UI 图标应随 `glassrefraction.png` 偏移；其他 UI 不应受影响；两个玻璃材质重叠时暂不计算组合折射。
- 缺一张玻璃贴图：玻璃自动禁用，不应有随机纹理采样或报错。
- `[GlassPBRMaterial] Enabled=0`：即使三张贴图存在也不绘制玻璃 pass。
- 调试：`PBRLight`/`PBRLightDiffuse`/`PBRLightSpecular` 分别显示所有直接光的合并、diffuse、specular；`GlassLight`/`GlassLightDiffuse`/`GlassLightSpecular` 对应玻璃材质。玻璃真实 diffuse 为 0，光照 Debug 用 `glassTint * glassOpacity` 可视化 diffuse 分量。

## 5. 阶段五：完整整合

- 同一 HUD 贴图不同 PBR 参数（通过复制材质目录到另一张贴图）应可区分。
- 粗糙表面反射模糊、光滑表面反射清晰、金属表面反射环境颜色。
- 夜间 UI 不会完全黑掉（有 ambient floor）。
- 切换菜单/暂停/恢复后状态正常。
- D3D9 Lost/Reset（Alt-Tab、分辨率、全屏切换）后无花屏/崩溃。
- 退出游戏时无崩溃/挂起。
- 长时间运行（30 分钟）无持续内存增长/句柄泄漏。

## 6. 日志与调试

`[General] DebugMode=1` 后每 60 帧输出光源识别/筛选、Cubemap 更新和渲染统计；`[Debug] ViewMode=Full|Base|Normal|AmbientLight|Reflection|PBRLight|PBRLightDiffuse|PBRLightSpecular|PBRRoughnessRaw|PBRRoughnessFiltered|PBRRoughnessAA|PBRRoughnessVariance|PBRLightSpecularBeforeAA|PBRLightSpecularAfterAA|PBRRoughness|PBRMetallic|Rim|DirectionalRim|Refraction|EdgeNormal|Facing|RimWidth|EdgeDistance|RimBand|RimMask|Bloom|CubeRaw|ReflectionDir|RayDir|BaseNormal|GlassColor|GlassOpacity|GlassRoughness|GlassMetallic|GlassSpecularMask|GlassNormal|GlassLight|GlassLightDiffuse|GlassLightSpecular|GlassAmbientLight|GlassReflection` 可以隔离查看各通道。旧名 `Environment` 仍解析为 `Reflection`。日志包括：

- `lightDebug ... registered=... raw(point/spot/dark/vehicle) ... kinds(...) ... selected(...) dropped(...)`
- `light[..] kind=... color=... pos=... dir=... range=... intensity=...`
- `lightRaw ... chosenSunDir=... gameVecDirToSun=... storedSun[...]...`
- `presentLights ... shadowLights=...`（`Present` 只采集灯光）
- `first skygfx reflection capture ...`
- `skygfx reflection capture failed: ...`
- `realtime reflection capture enabled/not needed ...`
- `first PBR draw ... source=... view=... points/spots/sun/ambient ...`

核心帧统计：

```text
frame=... pbrDraws=... fallback=... pbrHook=... fallbackNoMat=... env=1 source=Skygfx capture=... view=Full lights=... rawLights=... candidates=... kinds(...)
```

关键日志：

- `TXD hooks: OK/FAILED`
- `material scan: ...`
- `TXD runtime cache: ...`
- `skygfx reflection capture failed: ...`
- `another RenderWare camera is active`
- `PBR draw failed; falling back ...`

如果 PBR 不生效：

1. 检查材质目录两级名称是否与运行时 TXD/纹理名一致。
2. 检查日志 `noMaterial` 是否增长。
3. 检查纹理是否带 mask（字体/菜单）。
4. 检查 `pbrHook` 是否增长。
5. 检查窗口是否在 `Enabled=0`。

## 6.1 Phase 0 安全基线测试（本次修复）

先使用以下配置，仅保留 RenderWare Im2D PBR：

```ini
ApplyDirect3D=0
ApplyDirectVertexBuffer=0
RequireBackbufferForDirect=1
EnableIm2DPbr=1
EnableRefraction=0
EnableGlassPass=0
EnableBloom=0
VerifyStateRestore=1
Log=1
```

顺序：

1. Test A：`EnableIm2DPbr=0`，确认原版 Fist 透明区域与世界亮度正常。
2. Test B：只开启 `EnableIm2DPbr=1`，检查 Fist 和白底/Alpha。
3. Test C：开启动态光照。
4. Test D：开启 `EnableRefraction=1`；必须有独立 `glassrefraction.png`，需要透明洞折射时提供独立 `refraction_mask.png`。
5. Test E：开启 `EnableGlassPass=1`。
6. Test F：开启 `EnableBloom=1`。
7. Test G：恢复 `ApplyDirect3D=1`；`ApplyDirectVertexBuffer` 仍保持 0。

日志中应关注：

```text
StateGuard restore verification mismatch
SceneCapture failed ... msaa=...
PBR skipped ... blend state ...
StateGuard capture Get... failed
```

详细根因与修改见 [STABILITY_FIX_REPORT.md](STABILITY_FIX_REPORT.md)。

## 7. 回滚

- 删除 `UIShaders.asi` 和 `UIShaders/`。
- 恢复备份的 `gta_sa.exe`（如果使用过其他修改）。
- 本项目不修改原 TXD/模型/存档。
