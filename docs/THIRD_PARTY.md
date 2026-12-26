# 第三方组件与参考

## plugin-sdk

- 项目：https://github.com/DK22Pac/plugin-sdk
- 用途：GTA SA 1.0 US 类定义、地址、事件、游戏版本适配。
- 本仓库不复制 plugin-sdk 源码；构建时链接其 `Plugin_d.lib` / `Plugin.lib`，并使用其头文件。
- 许可证以 plugin-sdk 仓库为准。

## safetyhook / Zydis

- 来源：plugin-sdk 内的 `safetyhook/`。
- 用途：CTxdStore inline hook。
- 许可证以 safetyhook/Zydis 原仓库为准（MIT/BSD 风格；请随发布保留相应声明）。

## stb_image

- 文件：`third_party/stb/stb_image.h`
- 来源：https://github.com/nothings/stb
- 用途：PNG 解码，避免 D3DX9 运行时依赖。
- 许可证：public domain / MIT（见文件头部）。

## 用户提供的 Shadertoy PBR 可视化 Shader

- 用途：作为 PBR 视觉参考。
- 本项目采用了其中的 GGX 分布/几何/菲涅尔思路、`EnvBRDFApprox` 近似和 SH 辐照度思路；
- 未复制其菜单状态机、鼠标控制、SDF 文本/图形或场景射线步进代码；
- 这些参考代码仅作为算法来源，不随本模组分发。

## 参考逆向代码

- gta-reversed：https://github.com/gta-reversed/gta-reversed
- 用于核对：
  - `CSprite2d` 的直接 Im2D 绘制/字体批量路径；
  - `CPointLights` 的实际类型数值和字段；
  - `CFont`/`CTimeCycle`/`CWeather` 行为；
  - RenderWare 相机 view window 语义。
- 仅在开发阶段作为行为参考，未复制其源代码到本仓库。

## fxc

- Windows SDK 自带 HLSL 编译器。
- 仅构建期使用；运行时执行已生成的 ps_3_0 字节码。
