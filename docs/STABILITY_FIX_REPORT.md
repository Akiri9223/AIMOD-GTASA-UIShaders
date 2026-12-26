# UIShaders 渲染稳定性与透明度修复报告

日期：2026-12-24

本次按任务书 Phase 0-7 修复，不实现 UI Inspector、鼠标悬停检测或可视化调试面板。

## 1. 根因

### 1.1 透明区域出现白底

- `MaterialCatalog` 在没有 `refraction_normal.png` 时把普通 `normal.png` 当作折射法线。
- `UI_PBR.hlsl` 在没有独立 `refraction_mask.png` 时使用 `refraction_normal` 的 Alpha 作为折射遮罩，并在 Base Alpha 为 0 时仍将 `refrMask` 置 1。
- 折射分支无条件 `outAlpha = 1.0`，透明像素被写成不透明背景。
- `UI_Glass.hlsl` 的背景预填充 pass 同样无条件输出 `alpha = 1.0`，会把整个 UI 矩形写入背景。
- `hud/fist` 与 `script/WEAP0` 材质被配置成 `Metallic=1`、`Roughness=0`、`Glass Enabled=1` 且没有环境反射，图标容易变黑或只剩玻璃透明度。

修复：

- 删除 `refractionNormal = normal` 回退；没有专用 `refraction_normal.png` 时 `hasRefractionNormal=false`、`refractionEnabled=false`，并记录 warning。
- 没有独立 `refraction_mask.png` 时：

  ```hlsl
  refrMask = saturate(rawRefrMask * alpha);
  ```

- 普通图标没有独立遮罩时保持原始 Alpha，只对基础图案覆盖区域混合折射颜色，不再强制不透明。
- 有独立 `refraction_mask.png` 时仍允许透明洞折射，并预合成背景，保留玻璃对透明区域的折射能力。
- Glass 背景 pass 输出 Alpha 改为 `refrMask`，不再覆盖整个 UI 矩形。
- `hud/fist`、`script/WEAP0` 改为 `Metallic=0.0`、`Roughness=0.5`、`[Glass] Enabled=0`、`RefractUI=0`、`[Refraction] RefractionEnabled=0`，备份为 `material.ini.bak-pbrstate`。

### 1.2 UI 有时原版、有时 PBR，以及随机透明度

- 原 PBR 无条件关闭 `D3DRS_ALPHATESTENABLE`。
- Glass overlay 使用 `SRCBLEND=ONE`（预乘 Alpha）但 `UI_Glass.hlsl` 输出的是 Straight Alpha。
- PBR 主路径只恢复纹理和 Shader，大量 RenderState、Sampler、TextureStage、RenderTarget、Viewport、PS 常量依赖 StateBlock。
- PBR 还会修改 PS 常量 c0-c103。

修复：

- PBR 主路径不再关闭 Alpha Test，保留原始 `ALPHATESTENABLE/ALPHAREF/ALPHAFUNC`；Shader 输出 Alpha 仍为 `baseAlpha * vertexAlpha`。
- Glass Pass 统一使用 `SRCALPHA/INVSRCALPHA`，与 Straight Alpha Shader 一致。
- PBR 增加混合状态检查：`ALPHABLENDENABLE=1` 时只有 `SRCBLEND=SRCALPHA` 且 `BLENDOP=ADD` 才替换；`ONE/INVSRCALPHA`（预乘）或异常 BlendOp 回退原版。
- `StateGuard` 现在显式保存/恢复：
  - PS 常量 c0-c103；
  - Vertex Shader / Pixel Shader；
  - FVF / Vertex Declaration；
  - Stream Source 0、offset、stride；
  - Index Buffer；
  - Texture 0-15；
  - 16 个 Sampler 的 7 个关键状态；
  - 8 个 TextureStage 的 8 个关键状态；
  - 14 个 RenderState（含 SRGBWrite、AlphaBlend、AlphaTest、BlendOp）；
  - RenderTarget 0、Depth-Stencil、Viewport、Scissor Rect。
- Restore 顺序按任务书：StateBlock::Apply → RT/DS → Viewport/Scissor → Vertex/Declaration → Stream/Index → Texture/Sampler/TSS → RenderState → PS 常量 → Shader。
- 所有 Restore 调用检查 HRESULT；`VerifyStateRestore=1` 时读回比较并在不一致时记录 `StateGuard restore verification mismatch`，正常情况不输出。

### 1.3 折射 SceneColor 每 Draw 重新捕获

- `Im2DHook::TryRender/TryRenderIndexed/RenderDirect` 每次 UI Draw 都调用 `CaptureBackbuffer`。
- 这会在 HUD 已绘制后覆盖本节 SceneColor，也把当前 UI 混入折射背景。

修复：

- 删除所有 Im2D/Direct 里的逐 Draw Capture。
- 仅 `Plugin::OnRenderScene` 每帧捕获一次；UI/frame 阶段只使用本帧快照。
- Capture 失败时 `SceneColorValid=false` 且清除场景纹理，不使用旧帧。
- 新增 SceneCapture 日志字段：attempted/succeeded/HRESULT、source target、source width/height/format、MSAA、sceneColor size、valid。
- 当 `EnableRefraction=0` 且 `EnableGlassPass=0` 时跳过捕获，减少基准测试副作用。
- 多采样源仍通过 D3D9 `StretchRect` 解析；失败即关闭本帧折射并记录 HRESULT。

### 1.4 Direct UI 自动替换范围过宽

- 之前 `Confirmed` 和 `Probable` 都可能进入 Direct PBR。
- VB 路径每次 Draw 都 `Lock` 游戏 VB/IB。

修复：

- 只有 `Confirmed UI` 才能替换；`Probable/Unknown/Non-UI` 只记录并原样 Draw。
- `ApplyDirectVertexBuffer` 默认保持关闭；当前测试配置也关闭。
- `RequireBackbufferForDirect` 默认改为 1；仅 Backbuffer、无 MRT 的 Direct UI 才替换。
- Direct adapter 仍要求无 VS/PS、单 stage、兼容布局；其余安全回退。

### 1.5 KnownUiActive 深度

- 已为 RAII 深度计数器；本次额外防止错误递减导致计数器下溢，避免后续 Draw 被错误跳过。

### 1.6 日志

- Direct UI 日志按“纹理第一次”或“拒绝原因第一次”输出，避免每个 Draw 重复。
- Im2D 日志按材质/结果去重。
- 新增 PBR 日志字段：blend/src/dst/op、alphaTest/ref/op、vertexAlpha、refraction、refrMask、sceneValid。
- SceneCapture 仅状态变化时输出；StateGuard mismatch 每秒最多一条。

## 2. 修改文件

- `src/graphics/D3DContext.h`
- `src/graphics/D3DContext.cpp`
- `src/render/PbrRenderer.h`
- `src/render/PbrRenderer.cpp`
- `src/config/Config.h`
- `src/config/Config.cpp`
- `src/material/MaterialCatalog.cpp`
- `src/ui/Im2DHook.h`
- `src/ui/Im2DHook.cpp`
- `src/runtime/UiDetection.h`
- `src/runtime/UiDetection.cpp`
- `src/plugin/Plugin.cpp`
- `shaders/UI_PBR.hlsl`
- `shaders/UI_Glass.hlsl`
- `src/generated/UI_PBR_PS.h`
- `src/generated/UI_Glass_PS.h`
- `tests/TestMain.cpp`
- `docs/STABILITY_FIX_REPORT.md`
- `dist/UIShaders/config.ini`
- `dist/UIShaders/UI_PBR.hlsl`
- `dist/UIShaders/UI_Glass.hlsl`

运行目录材料配置改动：

- `A:\Vanilla GTASA\UI_PBR\Materials\hud\fist\material.ini`
- `A:\Vanilla GTASA\UI_PBR\Materials\script\WEAP0\material.ini`

## 3. 第一轮测试配置（Phase 0）

```ini
MonitorD3D9=1
TextureIdentity=1
ApplyDirect3D=0
ApplyDirectVertexBuffer=0
RequireBackbufferForDirect=1
UseDefaultMaterial=0
UseDefaultMaterialIm2D=0
EnableIm2DPbr=1
EnableRefraction=0
EnableGlassPass=0
EnableBloom=0
VerifyStateRestore=1
Log=1
```

此时仅保留 RenderWare Im2D PBR；Direct/UP、Direct VB、Refraction、Glass、Bloom 全部关闭。

## 4. 构建与测试

```text
Release UIShaders.asi 构建成功
UIPBRTests 全部通过
```

- `UIShaders.asi`: 2026-12-24 19:23:28
- 已安装到 `A:\Vanilla GTASA\UIShaders.asi`
- 配置已安装到 `A:\Vanilla GTASA\UI_PBR\config.ini`
- 完整备份：`backup\20261224-190247\`

## 5. 仍需实机确认

本次源码修复尚未在游戏中完成新一轮 Visual Test。

请按顺序执行：

- Test A：关闭 `EnableIm2DPbr`，确认原版 Fist 透明和世界亮度正常。
- Test B：`EnableIm2DPbr=1`，Refraction/Glass/Bloom=0，检查 Fist 透明区域和世界亮度。
- Test C：开启动态光照。
- Test D：开启 Refraction，确认 `refraction_normal.png`、独立 `refraction_mask.png`。
- Test E：开启 Glass。
- Test F：开启 Bloom。
- Test G：恢复 `ApplyDirect3D=1`，确认 6hud；VB 保持关闭。

当前尚不支持的绘制类型：

- 活跃的固定功能多纹理 Stage（Stage 1-7 启用）；
- 自定义 Vertex/Pixel Shader；
- 多 Stream VB；
- 不能转换的 Vertex Declaration；
- GPU-only 且无法 CPU 读取的纹理哈希；
- VB UI 样本（当前测试中未出现）。

## 6. 预期判断方式

- 若 `StateGuard restore verification mismatch` 出现：记录字段名，说明仍有关键状态未被驱动/StateBlock 恢复。
- 若 `SceneCapture failed ... msaa=...` 出现：需要调整 MSAA resolve 路径或禁用折射。
- 若 `PBR skipped ... blend state ...` 出现：该 UI 使用非 Straight Alpha 混合，安全回退原版。
- 若 fist 白底消失、Alpha 稳定，则 Phase 2/3 透明修复通过。
- 若原版世界贴图亮度不再变化，则 Phase 1 状态恢复通过。
