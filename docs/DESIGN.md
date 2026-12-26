# UIShaders 设计说明

## 1. 目标与非目标

目标：

- 不改写游戏原有 HUD、Radar、菜单、字体的布局、尺寸、动画、UV、Alpha 和绘制顺序。
- 只替换“最终像素颜色”的计算：在原有 UI 2D 绘制路径上插入一个 ps_3_0 像素着色器。
- 每个 UI 贴图可独立配置 PBR 资源；没有配置的贴图完全走原版。
- 环境反射来自实时 skygfx 2D sphere-map 或材质固定 `cubemap.png`；直接光来自游戏已有灯光/太阳。
- 32-bit D3D9 资源生命周期安全：设备丢失/重置、TXD 卸载、纹理重复加载。

非目标（第一版）：

- 不把 UI 变成真正的 3D 物体。
- 不创建新的游戏灯光、不修改游戏灯光生成逻辑。
- 不做 SSR、真实阴影、物理透明折射、HDR 环境图。
- 不做 Atlas UV 子区域材质（整张贴图一个材质）。
- 不重制/修改原 TXD 贴图。

## 2. 总体数据流

```text
CTxdStore hooks ──► TxdRegistry (dict → TXD name, raster → RwTexture + names)
                              │
RwIm2D device function hooks ─┤
                              ▼
                    MaterialCatalog.Find(txd, texture)
                              │
               ┌──────────────┴───────────────┐
               │ 未找到 / 不可安全处理          │ 找到材质
               ▼                              ▼
         original Im2D draw          PbrRenderer::RenderPrimitive
                                              │
                    ┌─────────────────────────┼─────────────────────────┐
                    ▼                         ▼                         ▼
             PBR maps + base           LightFrame + SH9           CameraFrame
                    │                         │                         │
                    └──────────────► ps_3_0 constants ◄───────────────┘
                                              │
                                     DrawPrimitiveUP
                                              │
                                   D3D StateBlock restore
```

## 3. UI Draw 拦截

### 3.1 为什么 Hook Im2D，而不是逐个 Hook CSprite2d::Draw

`CSprite2d` 有多个 `Draw` 重载，而且 `CFont::RenderFontBuffer` 通过 `CSprite2d::AddToBuffer` / `RenderVertexBuffer` 走批量路径。逐个 Hook 容易重复绘制、漏掉字体、破坏批处理。

RenderWare D3D9 的所有 2D 即时模式最终进入：

- `RwDevice::fpIm2DRenderPrimitive`
- `RwDevice::fpIm2DRenderIndexedPrimitive`

因此插件在 `RwEngineInstance` 可用后替换这两个函数指针：

```cpp
RwDevice& device = RWSRCGLOBAL(dOpenDevice);
device.fpIm2DRenderPrimitive = &HookPrimitive;
device.fpIm2DRenderIndexedPrimitive = &HookIndexedPrimitive;
```

原始函数指针被保存；没有 PBR 材质或任何安全检查失败时，按原参数调用原始函数。

### 3.2 当前纹理识别

Hook 入口通过：

```cpp
RwRaster* raster = nullptr;
RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster);
```

读取当前绑定 raster。然后查 `TxdRegistry`：

- `raster → RwTexture*`
- `RwTexture::name → textureName`
- `texture->dict → RwTexDictionary* → txdName`

TXD 名称来自 `CTxdStore` 槽位，而不是根据纹理外观猜测。

### 3.3 为什么保留 XYZRHW 顶点

`RwIm2DVertex` 是屏幕空间顶点（x/y/z/rhw + diffuse + u/v）。插件不重建 UI 顶点，只：

- 让 D3D 固定功能顶点管线继续处理 `XYZRHW`；
- 绑定原有 base texture；
- 用 `DrawPrimitiveUP` / `DrawIndexedPrimitiveUP` 提交**同一份顶点数据**；
- 只用自定义像素着色器替换颜色计算。

因此位置、Z、RHW、UV、顶点色、索引、图元类型和混合都不变。

### 3.4 不安全路径回退

以下情况直接走原始 Im2D：

- `RwRenderStateGet` 失败/无 raster；
- raster 不在 TxdRegistry；
- TXD/纹理名无法解析；
- 没有匹配材质；
- `RwTexture::mask[0] != 0`（字体/菜单 alpha mask）；
- PBR 纹理缓存未初始化；
- StateBlock Capture 失败；
- Draw 失败。

这一策略优先保证“原版 UI 不消失、不破坏文字”。

## 4. TXD / 纹理运行时注册

### 4.1 Hooks

| 函数 | 地址（1.0 US） | 作用 |
|---|---:|---|
| `CTxdStore::AddTxdSlot` | `0x731C80` | 记录 slot → TXD 名称 |
| `CTxdStore::SetCurrentTxd` | `0x7319C0` | 记录当前 dict → 名称，遍历纹理 |
| `CTxdStore::Create` | `0x731990` | 字典创建后注册 |
| `CTxdStore::LoadTxd(int, RwStream*)` | `0x731DD0` | 加载完成后注册 |
| `CTxdStore::LoadTxd(int, const char*)` | `0x7320B0` | 加载完成后注册 |
| `CTxdStore::RemoveTxd` | `0x731E90` | 卸载前移除 raster 映射 |
| `CTxdStore::RemoveTxdSlot` | `0x731CD0` | 移除槽位名称/字典映射 |

Hook 由 safetyhook inline hook 安装，原始调用走 trampoline。

### 4.2 名称来源

- TXD：`AddTxdSlot(const char* name)` 的实参；加载后通过 `CTxdStore::ms_pTxdPool->GetAt(index)->m_pRwDictionary` 关联到 `RwTexDictionary*`。
- 纹理：`RwTexture::name`。
- 不使用 UI 显示用途猜测名称。
- 无法解析时不做模糊匹配，保留原版。

### 4.3 生命周期

- `RemoveTxd` / `RemoveTxdSlot` 清理对应 raster 和 dict 映射。
- `RwTexture` 单独销毁（例如 `CSprite2d::Delete`）在 v1 没有单独 Hook；通常随 TXD 卸载清理。若纹理被单独销毁，后续就不会再被绘制；极端地址复用的陈旧映射风险记录在已知问题中。
- D3D 设备 Reset 不影响 `RwTexture`/raster 映射（RW 资源由游戏恢复）；PBR 自有纹理由 `PbrMaterialCache` 释放/重载。

## 5. 两级材质目录

扫描 `UIShaders/Materials`：

```text
Materials/<TXD>/<texture>/
```

- 所有名称 `Trim + ASCII lower + '/'→'\\'` 规范化。
- 第一级/第二级目录名来自实际文件系统，不读取其他配置猜测。
- 固定文件名：`normal.png`、`roughness.png`、`metallic.png`、`ao.png`、`emissive.png`。
- 大小写不敏感地查找这些文件名（兼容大小写敏感来源复制）。
- 可选 `material.ini` 提供该材质的默认值/倍数。
- 重复 key：保留先扫描到的，记录警告。
- `MaxMaterialCount` 限制扫描数量。

材质查找键：`normalize(TXD) + 0x1F + normalize(texture)`。

## 6. PBR 材质与 Shader

### 6.1 工作流

- Base Color：原 TXD 贴图 × 顶点色 RGB（保留原版 tint），sRGB→linear。
- Normal：切线空间法线；缺失时用平面法线。
- Roughness：贴图 R 通道或材质默认值，`[0.04,1]`。
- Metallic：贴图 R 通道或材质默认值。
- AO：贴图 R 通道或材质默认值；只乘环境漫反射/部分环境高光，不削弱直接光。
- Emissive：贴图 RGB × EmissiveIntensity。
- Alpha：`base.a × vertex.a`，完全不参与 Roughness/Metallic。

### 6.2 直接光

- Point：`CPointLight` 位置/范围/颜色。
- Spot：车辆灯（`CVehicle` forward）和脚本 Searchlight。
- Directional：Timecycle 太阳。
- BRDF：GGX D + Smith G + Schlick F + Metallic-Roughness。

### 6.3 IBL

- Specular：固定 Cubemap 使用 `texCUBElod`，`lod = roughness × (mipCount-1)`；实时 skygfx sphere-map 使用 `tex2Dlod`，当前为 LOD0。
- Diffuse：CPU 端 SH9 投影，shader 端 9 系数求值。
- Fresnel：Unreal `EnvBRDFApprox`（避免额外 BRDF LUT 资源）。
- 环境反射强度由每个材质的 `[Material] ReflectionIntensity` / `[Glass] ReflectionIntensity` 控制，原全局 `[Cubemap] EnvironmentIntensity` 已移除。
- 缺失环境时使用 Timecycle ambient + 小下限。

### 6.4 常量寄存器布局（ps_3_0）

| 寄存器 | 内容 |
|---|---|
| c0–c3 | camera position/right/up/forward |
| c4 | viewport width/height/1/w/1/h |
| c5 | virtual distance, tanHalfFovX/Y, facing |
| c6 | default roughness, default metallic, normal strength, base multiplier |
| c7 | emissive intensity, default AO, roughness multiplier, metallic multiplier |
| c8 | hasNormal/hasRoughness/hasMetallic/hasAO |
| c9 | hasEmissive, aoStrength, gamma, environmentValid |
| c10 | sun direction.xyz + intensity |
| c11 | sun color.rgb + ambient intensity |
| c12 | ambient.rgb + environment intensity |
| c13 | point count, spot count, mip count, prefilter |
| c14–c22 | SH9 |
| c23–c30 | point position.xyz + range |
| c31–c38 | point color.rgb + intensity |
| c39–c50 | spot position.xyz + range（12 个） |
| c51–c62 | spot direction.xyz + cosOuter |
| c63–c74 | spot color.rgb + intensity |
| c75–c86 | spot cosInner |
| c87–c100 | debug/rim/refraction/bloom/reflection/lightCounts/ambient |
| c101 | glass 参数：x=GlassEnabled，y=GlassNormalStrength |

主 UI PBR shader 使用 c0..c100 与 c102/c103；glass pass 读取 c101，c102 的 x/y 分别保存基础 PBR 和玻璃的环境反射强度，c103.x 保存最终 PBR 亮度倍率。所有常量仍低于 ps_3_0 常量上限。

## 7. UI 虚拟 PBR 表面

GTA SA HUD 没有真实世界坐标。插件在相机前方 `[VirtualSurface] Distance` 处建立虚拟平面：

```text
ndc = (screenUV * 2 - 1), y 翻转
ray = normalize(forward + right*ndc.x*tanHalfFovX + up*ndc.y*tanHalfFovY)
worldPos = cameraPos + ray * distance
V = -ray
N_plane = -ray
```

切线与副切线由 `ddx/ddy(worldPos)` 和 `ddx/ddy(uv)` 反解，支持旋转/裁剪 UV 的四边形；Normal Map 在此 TBN 中扰动。

这只是**近似**：所有 UI 共享一个前方平面，不代表每个 UI 元素真的位于世界中的那个点。反射/灯光位置因此是近似值。

## 8. 游戏灯光

### 8.1 CPointLights

- 读取 `CPointLights::NumLights` 与 `aLights[]`，上限 32。
- `CPointLight` 字段：位置、方向、范围、RGB、Entity、类型。
- 实际 SA 类型数值：0 point、1 directional、2 antilight、3/4 fog-only、5 smog。antilight/fog/smog 不作为物理光源。
- 通过车池位置与车辆前向匹配来源车辆；`entityAffected` 只作辅助，不单独决定车辆分类。匹配到的点/方向灯归入 Vehicle，并利用车辆 forward 推导为 Spot。
- 非车辆类型 0 归入 Point；非车辆类型 1 归入 SunDirectional；两者各自有独立预算和强度系数。
- 颜色归一化，强度取 max 分量并乘对应类别 INI 系数。

### 8.2 Searchlight

- 读取 `CTheScripts::NumberOfScriptSearchLights` / `ScriptSearchLightArray`。
- 同时读取 `CHeli::NumberOfSearchLights` / `HeliSearchLights`，覆盖警用直升机探照灯。
- `tScriptSearchlight` 提供 position/target/targetRadius/baseRadius；`tHeliLight` 提供 origin/target/targetRadius/power。
- 方向与锥角由位置/目标/半径几何推导。
- 原结构没有颜色/强度；`[Lighting] SearchlightColor*`、`SearchlightsIntensity` 是显式近似，不是伪造原生字段。

### 8.3 太阳

- `CTimeCycle::m_CurrentColours.m_nSunCore*`：太阳颜色（0..255）。
- `CTimeCycle::m_CurrentColours.m_fAmbient*`：环境光颜色。
- `CTimeCycle::m_VectorToSun[]`：太阳方向（优先），`m_vecDirnLightToSun` 备用。
- `CWeather::CloudCoverage` / `Rain`：天气衰减。
- 不新建太阳系统。

### 8.4 预算

- Point ≤ 8、Vehicle ≤ 4、Searchlight ≤ 4、SunDirectional ≤ 4；Spot 合计上限 12。
- 使用整个 UI 虚拟平面的 AABB 做范围相交；CPU 不做严格锥体裁剪，只按范围/强度/距离优先级排序。
- 筛选只决定预算和排序，不写入距离衰减；最终衰减在 HLSL 中逐像素计算，避免重复衰减。
- 预算可由 INI 调整，但不能超过 shader 数组上限。

## 9. 实时反射（skygfx Env 风格 2D sphere-map）

### 9.1 skygfx 的实现方式

skygfx 的 Env vehicle pipeline **不是 Cubemap 捕获**。它使用一张 2D 正方形环境图（sphere map）：

- `MakeEnvmapRasters()`：创建 `rwRASTERTYPECAMERATEXTURE` 作为颜色目标、`rwRASTERTYPEZBUFFER` 作为深度目标，再包一层 `RwTexture`。
- `RenderSphereReflections()`：临时把游戏主相机的 raster/z-raster 换成环境图目标，设置环境捕获的远裁剪和雾距离，清屏后调用 GTA 的 `CRenderer::ConstructRenderList()`、`RwCameraBeginUpdate`、`RenderRoads()`/`RenderEverythingBarRoads()`，再恢复主相机。
- shader 通过反射向量做球面映射：`normalize(R.xy) * (R.z * 0.5 + 0.5)`，然后翻转 Y 采样 2D 纹理。
- 没有六面、没有 CPU 回读、没有 D3D Cubemap 上传。

### 9.2 UIShaders 当前实现

- `EnvironmentManager` 创建一个正方形 2D 反射目标（`rwRASTERTYPECAMERATEXTURE` + Z-buffer）和 `RwTexture`。
- 在 `gameProcessEvent` 后、`RenderScene` 前，临时把游戏主相机 raster 切到该目标；`CaptureDistance` 按 skygfx `envMapFarClipMult` 解释为 `farClip = 60 * CaptureDistance`，雾距离为 `0.75 * farClip`。
- 清屏色使用 Timecycle 的 sky top，并按 skygfx Env 风格混入约 30% 白色。
- 通过 GTA 的 `CRenderer::ConstructRenderList()` 构建可见列表，过滤 ped/vehicle 后执行一次 `RwCameraBeginUpdate` + `RenderRoads()` + `RenderEverythingBarRoads()` + `RwCameraEndUpdate`。
- 每帧捕获；只有存在启用环境反射且无固定 `cubemap.png` 的材质时才启用实时捕获。
- D3D StateBlock、render target/depth/viewport、主相机 raster/far/fog、可见实体列表与关键 RenderWare render state 均在捕获后恢复。
- 捕获使用 SEH 保护；失败时保留上一次有效纹理，首次失败回退到环境光，不影响固定 Cubemap 材质。

### 9.3 Shader 采样

- 固定 Cubemap（材质目录存在 `cubemap.png`）：仍使用原来的 `EnvironmentCube` + `texCUBElod`，逻辑未改。
- 实时反射：`EnvironmentSphereTexture`（s15）使用 `EnvSphereUV(R)` + `tex2Dlod`；`ReflectionParams.w` 区分固定 Cubemap 与实时 sphere-map。
- `ReflectionParams.z=0` 时使用环境光 fallback；`[Material] EnableEnvironmentReflection` / `ReflectionEnabled` 继续作为每个材质的反射开关。
- 当前实时分支没有 mipmap/prefilter，roughness 仍采样 LOD0；固定 Cubemap 保持原 mip 逻辑。
- 没有移植 skygfx 的 `CEntity::GetIsOnScreen` 球形可见性 hook；实时捕获仍使用游戏相机的正常视锥裁切。

## 10.1 独立玻璃系统

玻璃没有塞进主 UI PBR 单 shader：ps_3_0 的临时寄存器在加入完整玻璃 BRDF 后会超过 32 个。因此使用独立 `UI_Glass.hlsl`/`UI_Glass_PS.h`，并把绘制拆成三个 pass，实现 Glass-UI Integrated Compositing：

1. **Glass background pass**：内部 viewMode 37。计算折射背景，输出 alpha=1；它只负责 UI 下面的折射背景。
2. **Base UI pass**：普通 `UI_PBR.hlsl` 以 `RefractionParams.z=0` 运行；输出原 UI PBR 颜色和 BaseTexture alpha。
3. **Glass color/reflection pass**：内部 viewMode 38，使用预乘 Alpha 混合（SRC=ONE，DEST=INVSRCALPHA），输出 `glassColor * glassAlpha + glassSpecular`，alpha=glassAlpha。因此玻璃颜色和玻璃高光都覆盖在 UI 之上。

最终效果等价于：

```text
uiIntegrated = lerp(refractedBackground, uiColor, uiAlpha)
final = lerp(uiIntegrated, glassColor, glassAlpha) + glassSpecular
```

- `glassColor` 的 RGB 和 Alpha 都来自 `glass.png`，不再作为乘法 Tint。
- 动态灯光高光和环境反射在 glassSpecular 中相加，只受 `glassmaterial.B`、`[Glass] ReflectionIntensity` 等控制。
- `refraction_normal.png` 的 Alpha 只在折射 UV/Mask 计算中起作用。
- 玻璃背景 pass 的 alpha=1 消除了之前 base alpha 与 glass alpha 双重混合造成的锯齿透明带。
- 玻璃 debug 模式直接使用 glass pass 输出，不叠加 Base UI。

- `glass.png`：RGB 做 gamma 解码；A 线性，不 gamma 解码。
- `glassmaterial.png`：R roughness、G metallic、B specular mask、A reserved，全部线性。
- `glassnormal.png`：线性切线空间法线，使用与主 PBR 相同的屏幕切线基（tangent=+CameraRight，bitangent=-CameraUp，base=+CameraForward）。
- `glass.png` 的三张文件缺任意一张时，材质扫描阶段自动禁用；材质级 `[Glass] Enabled=0` 也可禁用。
- 由于三个 pass 都在 gamma 目标上进行 Alpha/加法混合，最终显示语义遵循游戏目标混合；玻璃内部颜色计算仍在 shader 内先转线性再按 gamma 输出。

## 10. Alpha、混合与状态

- Shader 输出 `float4(color, base.a * vertex.a)`。
- 普通 UI PBR 不修改 `D3DRS_ALPHABLENDENABLE`、Src/Dest blend、AlphaTest、Scissor、ZTest/ZWrite；这些由游戏设置，StateBlock 在自定义 draw 后恢复。
- glass background/UI pass 使用 SrcAlpha/InvSrcAlpha；glass color/spec pass 使用 ONE/InvSrcAlpha 预乘混合并关闭 AlphaTest；StateGuard 完整恢复游戏状态。
- 透明区域不写 Roughness/Metallic；环境高光乘 `saturate(alpha*4)` 减少透明边缘高光。
- 带 mask 的纹理回退原版。
- 不做 premultiplied-alpha 转换。

## 11. D3D9 资源生命周期

- `D3DContext`：从 `RwD3D9GetCurrentD3DDevice()` 取设备；创建 `D3DSBT_ALL` StateBlock；检查 ps_3_0。
- `PbrRenderer`：`CreatePixelShader` 使用内嵌字节码；材质纹理 `D3DPOOL_MANAGED`。
- `PbrMaterialCache`：按材质 key 懒加载普通 PBR 贴图与三张玻璃贴图；失败项回退默认/禁用玻璃；设备丢失时释放，Reset 后按需重载。
- `EnvironmentManager`：设备丢失释放 Cube/Capture 相机；Reset 重建并强制刷新。
- `TxdRegistry`：TXD 卸载清理映射。
- `Im2DHook`：Lost 时卸载，Reset 后重装。

## 12. 性能策略

- 不在每次 Draw 创建 Shader/纹理；材质和纹理缓存。
- 实时 skygfx sphere-map 与 UI 绘制分离，每帧在主场景渲染前捕获；固定 Cubemap 仍按材质优先使用。
- 只有匹配材质的 draw 才做 StateBlock + PBR；其余零额外 D3D 工作。
- 灯光预算固定上限。
- 材质纹理懒加载，避免启动时加载全部 PNG。
- 可调实时捕获分辨率 `Resolution` 与捕获距离倍率 `CaptureDistance`；固定 Cubemap 不受影响。

## 13. 阶段实现状态

| 阶段 | 代码 | 编译 | 实机验收 |
|---|---|---|---|
| 1 UI Hook | 完成 | 通过 | **待测** |
| 2 基础 PBR 材质 | 完成 | 通过 | **待测** |
| 3 实时反射 | 完成（skygfx 2D sphere-map，固定 Cubemap 保留） | 通过 | **待测** |
| 4 动态灯光 | 完成 | 通过 | **待测** |
| 5 完整整合 | 完成 | 通过 | **待测** |

“完成”指代码路径和资源管理已实现；“实机验收”指按 [TESTING.md](TESTING.md) 在原版 1.0 US 游戏中逐项确认。当前环境没有游戏安装，不能声称已经通过实机验收。
