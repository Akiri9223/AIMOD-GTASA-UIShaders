# Universal D3D9 UI Detection & PBR Rendering — Compatibility Report

Date: 2026-12-24

## Current test baseline

Latest in-game run analyzed: 2026-12-24 18:16 (GTA SA 1.0 US, 6hud loaded).
Installed ASI during that run: 2026-12-24 18:13:20.

Log facts:

- `UIDraw applied=1`: 95
- `reject=extra-stage`: 0
- warnings/errors: 0
- 6hud wallet: `applied=1`, `stages=0x1`, `extraActive=0`
- 6hud engine/fuel/radar: `material=__default__`, `applied=1`
- `index-primitive` rejections dropped from 2730 to 6 after strip/fan
  expansion was enabled
- Remaining rejection categories: `layout`, `multi-stream`, a small number of
  `index-primitive`

The remaining `layout` samples inspected were offscreen vertex-shader draws
(`rt=offscreen`, `vs=1`, `decl` with POSITION/NORMAL/BLENDINDICES etc.), not UI
icon draws. They are correctly left on the original D3D9 path.

## Confirmed working

- RenderWare Im2D path (`UI2D applied=1`).
- 6hud direct fixed-function `DrawPrimitiveUP` path:
  - detected as UI;
  - texture identity from `D3DXCreateTextureFromFileExA` path;
  - `External/6hud` SourcePath material and `__default__` fallback;
  - PBR applied;
  - original draw skipped only after successful PBR.
- PBR texture state restore:
  - `StateGuard` explicitly restores texture stages 0..15 and shaders;
  - PBR base texture is captured before binding PBR textures.
- Earlier 6hud `stages=0x177 -> extra-stage` regression no longer appears in
  the 18:16 run.
- `index-primitive` reduction confirms indexed triangle strip/fan conversion
  is active for compatible draws.

## Current direct adapter contract

The direct adapter can replace a draw only when all applicable checks pass:

- no Vertex Shader and no Pixel Shader;
- FVF `XYZRHW + DIFFUSE + TEXn (n >= 1)`, or a Vertex Declaration containing
  stream-0 `POSITIONT FLOAT4`, `COLOR D3DCOLOR`, `TEXCOORD0 FLOAT2`;
- declaration required fields fit the vertex stride without overlap;
- non-color/non-texcoord extra declaration elements are ignored;
- `ApplyDirect3D=1` for UP; additionally `ApplyDirectVertexBuffer=1` for
  `DrawPrimitive` / `DrawIndexedPrimitive`;
- indexed formats: 16/32-bit, normalized to zero-based 16-bit indices;
- triangle list/strip/fan (strip/fan expanded to list);
- only stream 0 for VB;
- CPU Lock succeeds for VB/IB;
- single base stage; extra fixed-function stages must be disabled (stage 8..15
  are ignored when there is no shader);
- explicit material match or `UseDefaultMaterial=1`;
- classification Confirmed/Probable;
- draw is not inside menu/pause/capture/internal PBR.

All other draws execute the original D3D9 function once.

## Remaining known limitations

- Active fixed-function texture stages 1..7 are not merged into the PBR base
  texture; those draws fall back.
- Complex custom vertex/pixel shaders are not replaced.
- Multiple vertex streams are not merged; they fall back.
- VB/IB UI samples were not present in the latest run; the path exists and is
  covered by unit tests/validation logic, but not by an in-game UI sample yet.
- `ContentHash` remains 0 in the test config; `rhash`/`chash` are empty.
- Im2D default material fallback is implemented but disabled
  (`UseDefaultMaterialIm2D=0`).
- `RequireBackbufferForDirect=0`; render-target safety guard is opt-in.
- General FVF layout support (NORMAL/PSIZE/SPECULAR/TEXn) was built after the
  18:16 test and could not be installed while the game was still running; it
  remains to be installed and tested after the game exits.

## Stage status

- Phase 1 state/vertex tracking: implemented for the main D3D9 hook set,
  including SetVertexDeclaration, SetSamplerState, StateBlock::Apply,
  RenderTarget/DepthStencil and explicit StateGuard texture restore.
- Phase 2 classification: FVF/declaration/ortho/menu/Z/alpha/geometry/usage
  evidence implemented.
- Phase 3 texture identity: TXD, RwTexture, D3D CreateTexture, D3DX A/W and
  ExA/W path tracking; ContentHash coverage remains limited by CPU-readable
  raster/D3D data.
- Phase 4 direct UP PBR: validated on 6hud.
- Phase 5 indexed UP: 16/32-bit indices and minVertexIndex supported; strip/fan
  normalization added; not independently sample-validated.
- Phase 6 VB/IB: safe CPU lock/copy and index validation implemented; no UI
  sample observed yet.
- Phase 7 multi-stage/simple shader: active multi-stage and custom shaders are
  conservatively preserved; no shader-semantic merging is attempted.
- Phase 8 compatibility/performance: baseline report recorded here; further
  long-run/multi-mod testing remains.

## Verification commands

```powershell
& 'B:\CMake\bin\cmake.exe' --build build --config Release --target UI_PBR
& 'B:\CMake\bin\cmake.exe' --build build --config Debug --target UIPBRTests
& '.\build-tests\UIPBRTests.exe'
```

Both targets build and unit tests pass as of the latest source tree.
