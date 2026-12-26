# Hook 地址、数据结构与来源

目标版本：**GTA San Andreas PC 1.0 US**，镜像基址 `0x400000`，32-bit。
所有地址来自 `plugin-sdk` 当前 checkout（`B:/plugin-sdk-master`）以及 gta-reversed 的公开逆向代码交叉核对。

## 1. CTxdStore inline hooks（必须最早安装）

| 符号 | 地址 | 签名（SDK） | 用途 |
|---|---:|---|---|
| `CTxdStore::AddTxdSlot` | `0x731C80` | `int(char const*)` | 记录 slot index → 名称 |
| `CTxdStore::SetCurrentTxd` | `0x7319C0` | `void(int)` | 注册当前 dict 的纹理 |
| `CTxdStore::Create` | `0x731990` | `void(int)` | 字典创建后注册 |
| `CTxdStore::LoadTxd` | `0x731DD0` | `bool(int, RwStream*)` | 加载完成后注册 |
| `CTxdStore::LoadTxd` | `0x7320B0` | `bool(int, char const*)` | 文件加载完成后注册 |
| `CTxdStore::RemoveTxd` | `0x731E90` | `void(int)` | 卸载前清理 |
| `CTxdStore::RemoveTxdSlot` | `0x731CD0` | `void(int)` | 清理 slot 名称/映射 |

### 使用的数据

- `CTxdStore::ms_pTxdPool`：`CPool<TxdDef>*`
- `TxdDef::m_pRwDictionary` (0x0)：`RwTexDictionary*`
- `RwTexture::raster`
- `RwTexture::dict`
- `RwTexture::name`
- `RwTexture::mask`

TXD 名称不存于 `RwTexDictionary` 本身，因此必须从 `AddTxdSlot`/加载流程捕获；这是“运行时真实名称”的来源。

## 2. RwIm2D device hooks

不 Hook 固定游戏地址，而是在 `initRwEvent` 后读取 `RwEngineInstance`：

```cpp
RwDevice& device = RWSRCGLOBAL(dOpenDevice);
device.fpIm2DRenderPrimitive
device.fpIm2DRenderIndexedPrimitive
```

保存原函数指针并在失败时转发。覆盖：

- `CSprite2d::Draw(...)` 系列
- `CSprite2d::DrawWithBilinearOffset`
- `CSprite2d::RenderVertexBuffer`（字体/批量）
- 其他直接 `RwIm2D*` 的 UI 绘制

不依赖 `CSprite2d::Draw` 的重载地址，因此不会因为某个重载被内联/转发而漏掉。

### 当前纹理

```cpp
RwRaster* raster = nullptr;
RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster);
```

## 3. 事件地址（plugin-sdk，1.0 US）

| 事件 | 地址 | 用途 |
|---|---:|---|
| `initRwEvent` | `0x5BF3A1` | D3D/材质/Hook 初始化 |
| `initGameEvent` | `0x748CFB` | 重试/刷新 TXD |
| `gameProcessEvent` | `0x53E981` | 稳定游戏阶段、`RenderScene` 前执行 skygfx 风格 2D sphere-map 捕获 |
| `drawingEvent` | `0x53E293` | 相机、灯光采集（UI 前） |
| `renderSceneEvent` | `0x53EABF` | 主场景渲染后采集折射用 backbuffer |
| `gameProcessEvent.after` | `0x53E981` | 按需实时反射捕获；纯固定 Cubemap 材质不捕获 |
| `IDirect3DDevice9::Present` | vtable index 17 | 当前稳定默认未安装；代码保留用于受控调试 |
| `CPointLights::AddLight` | `0x7000E0` | 当前稳定默认未安装；代码保留用于灯光快照调试 |
| `d3dLostEvent` | `0x7F795B...` | 释放 D3D 资源 |
| `d3dResetEvent` | `0x7F79E1...` | 重建资源 |
| `shutdownRwEvent` | `0x53D910` | 卸载 Hook |

这些是 plugin-sdk 现有的 Hook 地址；不是本插件新发明的地址。

## 3.1 运行时纹理身份与 UI 检测 Hook

`TextureIdentityRegistry` 在 `EarlyInstall` 安装 RenderWare 纹理级 inline hooks：

| 函数 | 地址 |
|---|---:|
| `RwTextureRead` | `0x4C7510` |
| `RwTextureSetRaster` | `0x7F35D0` |
| `RwTextureCreate` | `0x7F37C0` |
| `RwTextureDestroy` | `0x7F3820` |
| `RwTextureSetName` | `0x7F38A0` |
| `RwTextureStreamRead` | `0x8046E0` |
| `RwD3D9DDSTextureRead` | `0x820A10` |

`UiDetection` 在设备就绪后按 `IDirect3DDevice9` vtable 索引安装 inline hooks（仅 `[UI] MonitorD3D9=1`）。Hook 内使用带 `STDMETHODCALLTYPE` 的类型化原始函数指针（`__stdcall`）调用原方法；不得使用 `safetyhook::ccall`，因为该 helper 按 `__cdecl` 调用会导致 COM 方法栈不平衡。状态 Hook 只记录；Draw Hook 在 `ApplyDirect3D=1` / `ApplyDirectVertexBuffer=1` 且严格匹配时可能调用 PBR，否则调用原始方法一次：

| 方法 | vtable index |
|---|---:|
| `CreateTexture` | 23 |
| `SetRenderTarget` | 37 |
| `SetDepthStencilSurface` | 39 |
| `SetTransform` | 44 |
| `SetViewport` | 47 |
| `SetRenderState` | 57 |
| `SetTexture` | 65 |
| `SetTextureStageState` | 67 |
| `SetSamplerState` | 69 |
| `SetScissorRect` | 75 |
| `DrawPrimitive` | 81 |
| `DrawIndexedPrimitive` | 82 |
| `DrawPrimitiveUP` | 83 |
| `DrawIndexedPrimitiveUP` | 84 |
| `SetVertexDeclaration` | 87 |
| `SetFVF` | 89 |
| `SetVertexShader` | 92 |
| `SetStreamSource` | 100 |
| `SetIndices` | 104 |
| `SetPixelShader` | 107 |

`D3DXCreateTextureFromFileA/W` 与 `D3DXCreateTextureFromFileExA/W` 是 best-effort 动态解析：从已加载的 `d3dx9_*.dll` 导出表取地址后安装 inline hook，找不到就跳过。不会链接 D3DX 运行时。`ExA/W` 可记录 6hud 这类加载外部 DDS 的模组路径；其固定功能 UP/VB 绘制可在严格匹配时由直连适配器应用 PBR，自定义 Shader 绘制保持原始。

Hook 回调在 Im2D/PBR/反射捕获内部使用 `Im2DHook::KnownUiActive` 保护，避免递归和污染内部状态；只做状态/身份记录，不读取 GPU 采样结果。

`MonitorHookMask` 按位决定安装哪些 Hook，默认 `0`（不安装任何 Hook）：

| bit | Hook |
|---:|---|
| 0 | CreateTexture |
| 1 | SetTransform |
| 2 | SetViewport |
| 3 | SetRenderState |
| 4 | SetTexture |
| 5 | SetTextureStageState |
| 6 | SetScissorRect |
| 7 | DrawPrimitive |
| 8 | DrawIndexedPrimitive |
| 9 | DrawPrimitiveUP |
| 10 | DrawIndexedPrimitiveUP |
| 11 | SetFVF |
| 12 | SetVertexShader |
| 13 | SetStreamSource |
| 14 | SetIndices |
| 15 | SetPixelShader |
| 16 | SetVertexDeclaration |
| 17 | SetSamplerState |
| 18 | StateBlock::Apply |
| 19 | SetRenderTarget |
| 20 | SetDepthStencilSurface |

Draw/CreateTexture 回调不会调用额外的 D3D9 COM 方法：Draw 只使用 SetTexture 缓存中的指针作为查询键，CreateTexture 使用原始参数构造 `D3DSURFACE_DESC`。每个 Hook 单独安装并记录成功或失败；任一项失败时全部回滚。完整开关为 `0xFFFF`。

D3D9 COM 方法在 x86 上是 `__stdcall`；Hook 通过 `InlineHook::original<Fn>()` 获取类型化 trampoline 后直接调用，不经过 `ccall`。这一点是保证 `SetRenderState`、`SetTexture`、`SetStreamSource`、`SetIndices` 等状态方法不破坏调用方栈的关键。

## 4. CPointLights

`CPointLights.h`：

- `NumLights`：`0xC3F0D0`
- `aLights`：`0xC3F0E0`
- `MAX_POINTLIGHTS` 默认 32
- `CPointLight` 大小 `0x30`

字段：

| 字段 | 偏移 | 含义 |
|---|---:|---|
| `m_vecPosn` | 0x00 | 世界位置 |
| `m_vecDirection` | 0x0C | 方向（directional/spot 用） |
| `m_fRange` | 0x18 | 范围/半径 |
| `m_fColorRed` | 0x1C | R |
| `m_fColorGreen` | 0x20 | G |
| `m_fColorBlue` | 0x24 | B |
| `m_pEntityToLight` | 0x28 | 关联实体 |
| `m_nType` | 0x2C | 类型 |
| `m_nFogType` | 0x2D | 雾类型 |
| `m_bGenerateShadows` | 0x2E | 阴影标记 |

**类型数值（实际 SA）**：

- 0 = point
- 1 = directional
- 2 = antilight
- 3/4 = only-fog
- 5 = smog

plugin-sdk 的 `ePointLightType` 名称（`PLTYPE_SPOTLIGHT` 等）较旧；代码使用数值语义：0 当点光，1 且关联车辆时当车辆 Spot，2/3/4/5 不作为物理光源。

## 5. Searchlight

`CTheScripts`：

- `NumberOfScriptSearchLights`：数量
- `ScriptSearchLightArray`：`tScriptSearchlight[8]`

`tScriptSearchlight` 关键字段：

| 字段 | 偏移 |
|---|---:|
| `bUsed` | 0x00 |
| `position` | 0x08 |
| `target` | 0x14 |
| `targetRadius` | 0x20 |
| `baseRadius` | 0x24 |
| `attachedEntity` | 0x44 |

原生结构没有颜色/强度字段。插件用 INI：

- `SearchlightColorR/G/B`
- `SearchlightsIntensity`

锥角由 `position → target` 和 `targetRadius/baseRadius` 几何推导，不新建 Searchlight 实体。

## 6. 太阳 / 环境

`CTimeCycle`：

- `m_CurrentColours.m_fAmbientRed/Green/Blue`（0..1）
- `m_CurrentColours.m_fDirectionalRed/Green/Blue`（旧版本误用作太阳颜色，已不再读取）
- `m_CurrentColours.m_nSkyTop*` / `m_nSkyBottom*`
- `m_CurrentColours.m_nSunCore*`（太阳光颜色；0..255）
- `m_VectorToSun[]`：当前 timecyc 的太阳方向（优先）
- `m_vecDirnLightToSun`：备用方向

`CWeather`：

- `CloudCoverage`
- `Rain`

太阳强度近似：

```text
color = normalize(m_nSunCoreR/G/B / 255)
intensity = max(m_nSunCoreR/G/B / 255) * SunDirectionalLightsIntensity * weather
weather = clamp((1 - CloudCoverage*0.55) * (1 - Rain*0.5), 0, 1)
```

环境光直接使用 `m_fAmbientRed/Green/Blue * AmbientIntensity`；环境镜面反射（固定 Cubemap / 实时 skygfx sphere-map）与 timecyc 环境漫反射已经分离。

灯光分类：

- `CPointLight` 的 `entityAffected` 不能可靠代表车辆来源；插件通过车池位置/前向匹配 `CPointLight` 与车辆，匹配到的归入 Vehicle 类。
- `CHeli::HeliSearchLights` 单独采集，与 `CTheScripts::ScriptSearchLightArray` 一起归入 Searchlight 类。
- 非车辆 `CPointLight` 点光归入 Point；非车辆方向光归入 SunDirectional；`CTimeCycle` 太阳归入 Sun。

## 7. CFont / CSprite2d 研究结论

- `CSprite2d::Draw` 的多数重载直接 `SetVertices` + `SetRenderState` + `RwIm2DRenderPrimitive`。
- `CFont::RenderFontBuffer` 通过 `CSprite2d::AddToBuffer` / `RenderVertexBuffer` 走 `RwIm2DRenderIndexedPrimitive`。
- 因此底层 Im2D Hook 能覆盖两者；无需伪造 `CSprite2d` 成员或字体内部缓冲布局。
- 字体纹理带 mask，v1 直接回退原版，避免破坏文字。

## 8. RenderWare 相机 / 视图窗口

- `RwCameraGetViewWindow` 返回的 view window 是半 FOV 的正切值；直接用 `tanHalfFov = viewWindow.axis`，不能再除以 nearClip。
- 实时反射使用游戏主相机当前 view window 与相机矩阵；不再创建 90° 六面捕获相机。
- 捕获期间临时把主相机 raster/z-raster 切换到 2D 反射目标，结束后恢复原值和 D3D/RW 状态。
- 实时反射的反射向量按 skygfx `sphere-map` 公式映射到 2D UV；固定 Cubemap 仍使用 D3D Cubemap 采样。

## 9. 未使用的接口（避免误解）

- 不读取 `CCoronas` 作为物理光源；Corona 只是可见光斑。
- 不创建新的 `CPointLights`。
- 不修改 `CTimeCycle`/`CWeather`。
- 不创建新的 Searchlight。
- 不调用粒子 `Update`，只调用 `FxManager_c::Render`。
