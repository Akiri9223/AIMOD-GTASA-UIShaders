# 构建说明

## 1. 依赖

- Windows 10/11
- Visual Studio 2026（本仓库实测 VS 18 / MSVC 19.51）或 VS 2022
- CMake ≥ 3.20
- Ninja 或 Visual Studio generator
- [plugin-sdk](https://github.com/DK22Pac/plugin-sdk)
- `fxc.exe`（Windows SDK 自带；仅重新生成 Shader 头时需要）

默认 plugin-sdk 路径：`B:/plugin-sdk-master`。可通过 `-DPLUGIN_SDK_DIR=...` 覆盖。

## 2. 目标约束

- **必须 32-bit / x86**。GTA SA 是 32-bit 进程；x64 ASI 不能加载。
- C++23（plugin-sdk 的 safetyhook 使用 `std::expected`/`std::ranges`）。
- Debug 使用 `/MTd` + `Plugin_d.lib`；Release 使用 `/MT` + `Plugin.lib`。
- 输出名：`UIShaders.asi`。

## 3. 准备 Plugin-SDK 库

plugin-sdk 仓库的预编译输出可能只有 `Plugin_d.lib`。Debug 构建可直接使用。

Release 构建需要 `Plugin.lib`。在本机用 MSBuild 编译：

```powershell
$env:PLUGIN_SDK_DIR = "B:\plugin-sdk-master"
& "B:\Visual Studio\cache\MSBuild\Current\Bin\MSBuild.exe" `
  "B:\plugin-sdk-master\plugin_sa\Plugin_SA.vcxproj" `
  /p:Configuration=Release /p:Platform=Win32 `
  /p:OutDir="A:\GTASAM~1\GTASAC~1\UISHAD~1\third_party\plugin-sdk-release\lib\" `
  /p:IntDir="A:\GTASAM~1\GTASAC~1\UISHAD~1\third_party\plugin-sdk-release\obj\" `
  /m /v:minimal
```

> 上面使用 8.3 短路径只是为了规避 MSBuild 对含空格路径的参数拆分；请按自己的目录调整。也可以把 `Plugin.lib` 放到 `PLUGIN_SDK_DIR/output/lib/`，CMake 会自动使用。

CMake 变量：

- `PLUGIN_SDK_DIR`：plugin-sdk 根目录。
- `PLUGIN_SDK_RELEASE_LIB`：Release `Plugin.lib` 路径；默认先找 `third_party/plugin-sdk-release/lib/Plugin.lib`，再退回 `PLUGIN_SDK_DIR/output/lib/Plugin.lib`。

## 4. 配置和构建

### Visual Studio generator（推荐）

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 `
  -DUIPBR_BUILD_ASI=ON -DUIPBR_BUILD_TESTS=ON

cmake --build build --config Debug --target UI_PBR
cmake --build build --config Release --target UI_PBR
```

Debug 版使用 `Plugin_d.lib`；Release 版使用 `Plugin.lib`。

### Ninja

先进入 x86 开发者命令行：

```bat
call "B:\Visual Studio\cache\VC\Auxiliary\Build\vcvarsall.bat" x86
cmake -S . -B build-ninja -G Ninja -DUIPBR_BUILD_ASI=ON -DUIPBR_BUILD_TESTS=ON
cmake --build build-ninja
```

如果 CMake 在 MSVC `showIncludes` 探测阶段卡住，使用 Visual Studio generator，或在 CMake 配置前设置：

```cmake
set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "Note: including file: ")
```

## 5. 运行测试

```powershell
cmake --build build --config Debug --target UIPBRTests
.\build-tests\UIPBRTests.exe
```

测试覆盖：

- 字符串/路径规范化；
- INI 解析、注释、引号、范围检查、配置快照；
- 两级材质目录扫描、大小写匹配、material.ini；
- 灯光预算和 spot 锥角筛选；
- skygfx 风格实时 2D sphere-map 反射捕获；固定 Cubemap 仍由材质提供。

## 6. 重新生成 Shader 字节码

```powershell
& "C:\Program Files (x86)\Windows Kits\10\bin\10.0.28000.0\x86\fxc.exe" `
  /nologo /T ps_3_0 /E main /O3 `
  /Fh "src/generated/UI_PBR_PS.h" /Vn "g_UI_PBR_PS" `
  "shaders/UI_PBR.hlsl"
```

玻璃 pass 使用独立入口，单独生成：

```powershell
& "C:\Program Files (x86)\Windows Kits\10\bin\10.0.28000.0\x86\fxc.exe" `
  /nologo /T ps_3_0 /E main /O3 `
  /Fh "src/generated/UI_Glass_PS.h" /Vn "g_UI_Glass_PS" `
  "shaders/UI_Glass.hlsl"
```

两个 shader 都通过 `#include "UI_PBR_BRDF.hlsl"` 复用 `EvaluateBRDF` / `AddPointLight` / `AddSpotLight`；同目录 include 会由 `fxc` 自动解析。`src/generated/UI_PBR_PS.h` 和 `src/generated/UI_Glass_PS.h` 已纳入源码，普通构建不需要 `fxc`。

## 7. 产物验证

```powershell
Get-Item dist\UIShaders.asi
dumpbin /dependents dist\UIShaders.asi
```

Release 预期只依赖：

- `KERNEL32.dll`
- `USER32.dll`
- `ntdll.dll`

无 `d3dx9_*.dll`、无调试 CRT、无 `VCRUNTIME140D.dll`。

PE 机器类型应为 `14C machine (x86)`。

## 8. 已知构建注意

- `Plugin.lib`（258 MB 左右）是 plugin-sdk 静态库，不是本项目源码；不要提交到普通源码仓库。
- VS 2022 对 C++23 `std::expected` 的支持取决于工具集版本；如果失败，升级 VS 或改用 plugin-sdk 对应提交。
- 本项目使用 `/GS-` 以减小 32-bit 栈保护开销；若调试崩溃，可临时在 CMake 中移除。
- `safetyhook` 编译时可能警告 `NOMINMAX` 重定义，无功能影响。
