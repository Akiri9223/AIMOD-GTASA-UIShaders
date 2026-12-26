# 已知问题与限制

## 0. 实时 skygfx 反射捕获时机与限制

实时反射已改为 skygfx Env vehicle pipeline 的方式：**单张 2D sphere-map**，不是六面 Cubemap。捕获在 **`gameProcessEvent` 之后、`RenderScene` 之前**执行：临时切换游戏主相机的 raster/z-raster 到反射目标，用 GTA 的 `CRenderer::ConstructRenderList()` + `RenderRoads()` + `RenderEverythingBarRoads()` 渲染一次世界，然后恢复主相机、Render Target、Depth、Viewport、RenderWare 状态和可见实体列表。动态灯光在 `Present` 后单独采集。

```ini
[Cubemap]
CaptureDistance=1.0
Resolution=256
```

- `CaptureDistance` 映射 skygfx `envMapFarClipMult`：捕获远裁剪/捕获球半径 = `60 × CaptureDistance`，范围 0.1..10。
- `Resolution` 映射 skygfx `envMapSize`：64/128/256/512/1024/2048，默认 256。
- 仅当至少一个启用反射且没有固定 `cubemap.png` 的材质存在时才执行；全部固定 Cubemap/关闭反射时不会捕获。
- 旧的 `Mode`、`CaptureMode`、`UpdateMode`、`UpdateInterval`、`SafeMode`、`PrefilterMode`、`EnvironmentIntensity` 等字段已全部删除。
- 捕获失败时保留上一次有效反射纹理；首次失败回退环境光。固定 Cubemap 路径不受影响。

实时捕获仍必须在实机中用 `first skygfx reflection capture ...` 和 `ViewMode=Reflection`/`CubeRaw` 确认；本轮无法在当前环境运行 GTA SA。

## 0.1 独立玻璃 pass

- 玻璃使用独立 `UI_Glass.hlsl` 和三个 pass（折射背景、UI PBR、玻璃颜色/高光覆盖）；只有配置了同时具备三张 glass 贴图且 `[Glass] Enabled=1` 的材质才会走玻璃绘制。ps_3_0 单 shader 在加入完整玻璃 BRDF 后会超过 32 个临时寄存器，因此这是必需的结构拆分。
- 玻璃动态高光只乘 `glassmaterial.B`，不乘 BaseTexture alpha 或 glass.png alpha。
- 玻璃不参与 Bloom；Bloom source 仍只包含 RimLight。
- 当前环境没有游戏进程，A–F 实机测试尚未执行；必须按 `docs/TESTING.md` 的 4.1 节验证。

## 1. 尚未实机验收

当前开发环境没有 GTA SA 1.0 US 安装，**没有在游戏进程内运行过**。已经完成：

- Visual Studio x86 Release 编译成功；
- Shader `fxc ps_3_0` 编译成功；
- 主机侧单元测试通过；
- PE 依赖检查（无 D3DX/调试 CRT）。

以下必须在实机验证，不能仅凭编译通过：

- Im2D 函数指针替换是否与所有 UI 路径兼容；
- `gameProcessEvent` 后临时切换主相机 raster 并运行 `CRenderer` 的实机行为；`Present` hook 现在只负责采集灯光；
- `CRenderer::ConstructRenderList`/`RenderRoads`/`RenderEverythingBarRoads` 在 `gameProcessEvent` 时机、捕获相机和临时 `TheCamera` 下的实际内容和副作用；
- `CPointLights` 在渲染结束后是否仍有本帧数据；当前用 `Present` 后采集与 `AddLight` 快照兜底；
- `m_vecDirnLightToSun` 的方向符号；
- 车辆灯是否进入 `CPointLights`，以及前灯/尾灯的识别结果；
- D3D StateBlock 恢复后 RenderWare 状态缓存是否完全一致；
- 字体/菜单 masked 纹理回退是否覆盖全部路径。

## 2. 实时 skygfx 反射的限制

- 实时反射是单张 2D sphere-map，不是 Cubemap；固定 `cubemap.png` 仍使用原 Cubemap+mip 路径。
- 捕获通过 GTA 的 `CRenderer` 可见实体列表完成（`ConstructRenderList` + `RenderRoads` + `RenderEverythingBarRoads`），不是 `RpWorldRender`。捕获前移除 `ENTITY_TYPE_PED` 和 `ENTITY_TYPE_VEHICLE`；HUD 不进入捕获 pass。
- **没有移植 skygfx 的 `CEntity::GetIsOnScreen` 球形可见性 hook**；实时捕获仍使用游戏相机的正常视锥裁切，因此镜头外物体可能不进入反射。
- 天空只清屏为 Timecycle 天空色，不渲染云/天空多边形；没有透明建筑/粒子的反射。
- 没有 CPU 回读、没有六面、没有实时 mipmap/prefilter；实时分支 roughness 采样 LOD0，固定 Cubemap 的 mip 逻辑不变。
- 捕获时主 RW 相机必须未 active；否则本次跳过并保留上次纹理。
- 仅当存在没有固定 `cubemap.png` 且启用环境反射的材质时才执行；纯固定 Cubemap 场景不会产生额外实时 pass。
- 没有 HDR 环境图；A8R8G8B8 会裁剪高亮天空/太阳。
- 没有阴影遮挡；建筑挡住灯光时 UI 仍会受该灯影响。
- 固定 `cubemap.png` 与实时 sphere-map 不会混用：固定 Cubemap 存在时优先使用固定结果。

## 2.1 运行时 UI 检测 / 纹理身份限制

- D3D9 monitor 默认是纯观察记录器；`ApplyDirect3D=1` 时只对严格匹配的固定功能 `DrawPrimitiveUP`/`DrawIndexedPrimitiveUP` 尝试 PBR，失败立即回退原始 Draw。`DrawPrimitive`/`DrawIndexedPrimitive`（Vertex Buffer）仍未转换。
- `MonitorHookMask` 默认 0，此时 `MonitorD3D9=1` 不安装任何 D3D9 Hook。必须按位逐个开启 Hook 进行隔离测试；完整监控（含 SetVertexDeclaration、SetSamplerState、StateBlock::Apply）使用 `0x7FFFF`。Draw/CreateTexture 回调内不再调用额外 D3D9 COM 接口（VB 读取的 Lock/Unlock 除外）。
- D3D9 监控使用 inline hook，但原始 COM 方法必须通过类型化 `STDMETHODCALLTYPE` (`__stdcall`) trampoline 调用。`safetyhook::ccall` 使用 `__cdecl`，会对 D3D9 COM 方法造成栈不平衡，禁止用于 `IDirect3DDevice9` Hook。其他 ASI 若也 inline hook 同一函数仍可能产生链式冲突。
- `D3DContext::StateGuard` 现在显式保存/恢复 16 个纹理 stage 绑定，避免 PBR 辅助贴图残留到后续 6hud/游戏 fixed-function Draw；`PbrRenderer` 的 base texture 也改为在绑定 PBR 贴图之前捕获，避免恢复后又被 PBR base 覆盖。这也解释了 StateBlock 刷新后曾出现的 `stages=0x177`。
- 无自定义 Shader 时，stage 8..15 的纹理绑定不会被固定功能管线使用，因此只记录为残留、不再作为拒绝条件；stage 1..7 仍要求 ColorOp/AlphaOp 同时为 DISABLE。StateBlock 刷新后可能看到较多的残留纹理绑定（例如 `stages=0x177`），这不一定表示 UI 使用了多纹理。
- RenderTarget / DepthStencil 状态会通过 Hook 和 StateBlock 刷新跟踪并写入 `UIDraw ... rt=... mrt=...`；只有 `RequireBackbufferForDirect=1` 时 `rt=offscreen` 或 `mrt=1` 才会触发回退，默认 0。
- `ApplyDirect3D=1` 时对严格匹配的 `DrawPrimitiveUP` / `DrawIndexedPrimitiveUP` 尝试 PBR；`ApplyDirectVertexBuffer=1` 时额外对 CPU 可 Lock 的严格匹配 `DrawPrimitive` / `DrawIndexedPrimitive` 尝试 PBR。VB 路径只支持 stream 0、至少 28 字节的 UI 布局（>28 的 padding 会压缩成 RwIm2DVertex）、TriangleList/Strip/Fan；索引绘制会把 TriangleStrip/Fan 展开成 TriangleList；索引支持 16 位和 32 位（32 位会在校验/扣除 minVertexIndex 后转成 16 位，超出 65535 则回退）。`DrawIndexedPrimitiveUP` 支持 minVertexIndex（会按 minVertexIndex 偏移顶点并对索引做相对化）；所有 16/32 位索引都会校验范围并转为 16 位相对索引，任一越界即回退。锁失败/越界/多 stream/不兼容布局均回退。`UseDefaultMaterial=1` 允许无显式材质匹配的兼容直接 UI 使用安全默认 PBR 参数（无玻璃/无环境反射/无 Bloom）。`UseDefaultMaterialIm2D=1` 额外允许无显式材质的 RenderWare Im2D UI 使用同一默认材质；默认 0，可能改变原版 HUD 外观并增加绘制开销。
- 同一纹理在不同 Draw Call 使用不同材质配置尚不支持；身份规则先决定一个材质。不同外部路径/哈希可用不同身份键；真正的 per-draw 规则仍需后续 adapter/context key。
- ContentHash 只在文件加载 Hook（`RwTextureRead`、`RwD3D9DDSTextureRead`、`D3DXCreateTextureFromFileA/W`、`D3DXCreateTextureFromFileExA/W`）中尝试一次，受 `[UI] MaxHashResolution` 限制；不会在 Draw/resolve 时锁定纹理。TXD 纹理和手工 `RwTextureCreate`/`CreateTexture` 纹理通常没有 ContentHash；GPU-only/default-pool 纹理锁定失败时也不会强行读取。
- `D3DXCreateTextureFromFileA/W` 与 `D3DXCreateTextureFromFileExA/W` 是 best-effort；内存加载和其他 D3DX 版本/入口没有被拦截，仍需手动 path/TXD/hash 规则。
- Vertex Declaration 要求 `POSITIONT FLOAT4`、`COLOR D3DCOLOR`、`TEXCOORD0 FLOAT2` 位于 stream 0；必要元素 offset 可以不是 0/16/20，会按字段转换；允许额外非位置/颜色/纹理坐标元素（如 NORMAL/TANGENT）并忽略，但额外 POSITION/COLOR/TEXCOORD 语义会保持回退。FVF 要求 `XYZRHW | DIFFUSE | TEXn`（n >= 1）；额外纹理坐标集会保留合法步长但 PBR 只读取 TEX0。
6hud 这类用 D3DX Ex 加载外部 DDS 的模组，Hook 可以记录路径/身份；只有其 Vertex Declaration/stride 与内部 `RwIm2DVertex` 完全匹配、单纹理且无自定义 Shader 时，`ApplyDirect3D=1` 才会尝试 PBR；不匹配时保留原始绘制。
- 运行时纹理 hook 和 D3D9 vtable hook 依赖 GTA SA 1.0 US 的 RenderWare 3.6 地址；与其他 ASI 的 vtable/hook 链可能存在相互影响。可用 `[UI] MonitorD3D9=0` / `TextureIdentity=0` 单独关闭。
- 没有全屏可视化 Inspector；当前调试为受限速的日志输出。
- `StateBlock::Apply` Hook 会在游戏状态块应用后通过 Get* 重新读取 CPU 状态缓存；PBR 自身的 StateGuard Apply 通过内部活动标记跳过，避免递归。该路径需要实机稳定性测试，若冲突可将 `MonitorHookMask` 降到 `0x3FFFF` 或更低。
- 运行时 hook 行为尚未在真实 GTA SA 进程中做长时间稳定性/兼容性测试。

## 3. 材质与 UI

- 带 RenderWare alpha mask 的纹理（`CFont` 的 `font1/font2` 等）回退原版。因此 PBR 默认**不会作用于字体**。
- v1 不支持 Atlas UV 子区域材质；整张贴图一个材质。
- 没有 Base Color 自定义文件；Base Color 必须是原 TXD 贴图。
- 材质 PNG 没有生成 Mipmap；缩小时可能有轻微锯齿/闪烁。
- 材质纹理缓存有 LRU 淘汰：超过 `MaxTextureCache` 时释放最久未使用的材质贴图；被释放的材质下次使用会重新加载。
- 如果某个 PBR 贴图加载失败，会永久使用默认值直到设备 Reset 或该材质被 LRU 淘汰后重载；不会每帧重试。
- 透明边缘的高光做了覆盖率衰减，但仍不是物理透明材质；半透明 UI 的折射/透射未实现。
- `material.ini` 是新增的可选文件；如果严格要求只有五张 PNG，可以完全不放，使用全局默认值。
- `[Performance] EnableShaderCache` 为保留项：当前实现始终只创建一次 Shader 并缓存，没有第二套 Shader 后端。

## 4. 灯光

- `CPointLights` 是临时帧数据；当前稳定默认在 `gameProcessEvent` 直接读取（Present/AddLight 运行 hooks 默认关闭，用于隔离菜单崩溃）。如果这个时机读不到车辆前灯/部分路灯，再单独启用 AddLight 快照路径做调试验证。
- 插件**只读取**游戏已有灯光，不创建/修改任何灯光。
- 车辆灯只有在进入 `CPointLights` 时才能读取；部分车辆灯光可能只通过 Corona/投影实现，不会进入本模组。
- `CCoronas` 没有被当作光源；Corona 是可见光斑，不等于物理照明。
- Searchlight 的原生结构没有颜色/强度字段；颜色/强度来自 INI，是显式近似。
- 车辆 Spot 的内/外锥角来自 INI，不是车辆原生字段；优先使用 `CPointLight::m_vecDirection`，只有方向为零时才回退到车辆 forward。`m_vecDirection` 的语义仍建议实机确认。
- 灯光筛选使用整个 UI 虚拟平面的 AABB；筛选阶段只做范围判断和排序，不把距离衰减写入灯光数据，最终衰减只在 Shader 逐像素执行。
- 灯光强度/范围是游戏字段，单位与物理单位不一定一致；通过 INI multiplier 调整。
- 没有灯光遮挡/阴影。
- 太阳方向按 `CClock` 的 `sin(hourAngle), 1, 0.2-cos(hourAngle)` 计算（与 GTA 的太阳轨迹公式一致），`m_VectorToSun`/`m_vecDirnLightToSun` 仅作零向量兜底；如果实机发现方向符号相反，修改 `GameLightCollector::CollectSun`。日志会同时输出 chosen/gameVec/stored 三个方向以便核对。
- Timecycle 的 `m_nSunCore*` 按 0..255 归一化，`m_fAmbient*` 按浮点值读取；不同版本如出现异常亮度需结合实际日志中的 `sunCore`/`ambient` 值调参。

## 5. 渲染状态与兼容性

- 每次 PBR Draw 使用一个 `D3DSBT_ALL` StateBlock 的 Capture/Apply；这是正确性优先的实现，UI draw 很多时会有 CPU 开销。后续可做状态缓存/批量。
- StateBlock 不保证恢复 Shader 常量；我们只改像素着色器常量，后续游戏 Shader 通常会重新设置，但极端情况下可能有一帧常量污染。
- 插件直接调用 `RwD3D9SetTexture` 重新绑定当前纹理；如果其他 ASI 也在 Hook Im2D/纹理状态，可能与它冲突。
- 其他 ASI 若在插件之后替换 `RwDevice::fpIm2D*`，本插件会被绕过；若在本插件之前替换，本插件保存的是对方的函数指针并会转发。
- 没有做多线程保护；假设 UI 绘制在游戏渲染线程。

## 6. 32-bit 与性能

- 32-bit 地址空间有限；大量高分辨率 PNG/大 Cubemap 可能 OOM。
- 首次加载某个材质时会在 UI 绘制中同步解码 PNG，可能造成一帧卡顿。
- 实时反射每帧额外渲染一次世界（单张 2D 目标），固定 Cubemap 场景不会执行该 pass。
- 每个 PBR Draw 都有 StateBlock 开销；如果全 HUD 都配置材质，低端机可能掉帧。
- `MaxPointLights=8` 等预算受 ps_3_0 常量/指令限制；不要试图调到超过数组上限。

## 7. 配置/日志

- 配置只在启动时读取；修改 INI 后需要重启游戏。
- 日志文件在 `UIShaders/UIShaders.log`，超过 4 MB 轮换为 `.old`。
- `DebugMode=1` 在 Present 后每 60 帧输出光源识别/筛选；Cubemap 状态和每 300 帧渲染统计；常规日志仍会记录初始化/错误。`[Debug] ViewMode` 可切换 Base/Normal/Direct/Environment/Sun/Point/Spot/Full。
- 如果 `UI_PBR` 目录不可写，日志初始化失败，PBR 不会启用；请检查权限/杀软。

## 8. 兼容性

- 只面向 **1.0 US**。其他版本（1.01、Steam、Definitive、移动版）地址不同，不能使用。
- 需要 32-bit ASI Loader。
- 没有在 Windows 7 上验证；PNG 解码使用 stb_image，不依赖 WIC，理论上兼容较老系统。
- 没有 D3DX 依赖，但需要游戏本身能创建 D3D9 设备并支持 ps_3_0。
