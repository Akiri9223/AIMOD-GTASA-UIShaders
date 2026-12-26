# Runtime UI Detection, Texture Identity and Material Registry

This document describes the TXD-independent UI PBR path introduced in this
build. The deterministic RenderWare Im2D hook remains the primary UI adapter.
The D3D9 monitor and runtime texture identity system extend detection and
manual configuration without forcing PBR onto arbitrary custom draw pipelines.

## 1. Modules

| Module | Responsibility |
|---|---|
| `ui/Im2DHook` | Known-good RenderWare 2D UI adapter. Every call is **Confirmed UI**. |
| `runtime/TextureIdentity` | Tracks RwTexture, RwRaster and D3D9 texture objects, source paths, hashes and generations. |
| `runtime/UiDetection` | Observation-only D3D9 draw/state monitor, confidence classification and debug logging. |
| `material/MaterialCatalog` | TXD-compatible material folders plus identity rules for paths, hashes, aliases, priority and exclusion. |
| `render/PbrRenderer` | Existing PBR/glass renderer used by the RenderWare Im2D path (direct-texture support is retained only for a future validated adapter). |

## 2. UI Detection

### 2.1 Confirmed UI

`RwIm2DRenderPrimitive` and `RwIm2DRenderIndexedPrimitive` are still intercepted
by `Im2DHook`. This covers original HUD sprites, fonts, radar and most third-party
mods that draw through RenderWare 2D. Those draws are classified as
`Confirmed` with confidence 100.

### 2.2 Direct D3D9 monitoring

When `[UI] MonitorD3D9=1` and `MonitorHookMask` selects hooks, a lightweight
observation-only monitor tracks:

- `CreateTexture`
- `SetTransform` (projection)
- `SetViewport`, `SetScissorRect`
- `SetRenderState` (Z, ZWrite, AlphaBlend)
- `SetTexture`, `SetTextureStageState`
- `SetFVF`, `SetVertexShader`, `SetPixelShader`
- `SetStreamSource`, `SetIndices`
- `DrawPrimitive`, `DrawIndexedPrimitive`,
  `DrawPrimitiveUP`, `DrawIndexedPrimitiveUP`

Draws are scored from multiple features:

- Z test / Z write disabled
- alpha blending enabled
- orthographic projection (`D3DTS_PROJECTION` identity-style check)
- `D3DFVF_XYZRHW` vertex position
- menu phase (`FrontEndMenuManager.m_bMenuActive`)
- known runtime texture identity and material match
- small triangle primitive / small vertex-count geometry evidence
- prior texture usage history (UI vs non-UI counts, weak evidence only)
- custom vertex/pixel shader penalty
- world-like Z+ZWrite+opaque penalty

Classification is one of:

- `Confirmed`: high score plus menu/ortho/XYZRHW evidence
- `Probable`: score at or above `[UI] MinConfidence`
- `Unknown`: some UI features, but below threshold
- `NonUi`: world-like or insufficient UI evidence

The score is logged and exposed in the periodic UI statistics. A direct draw is
replaced only when it is classified as UI **and** the explicit direct-adapter
configuration, strict vertex layout, material rule, and safe state checks all
pass; otherwise the original D3D9 draw remains.

Draw and CreateTexture callbacks perform **no additional D3D9 COM calls**:
texture identity comes only from the `SetTexture` CPU cache and already
registered records, and `CreateTexture` builds its surface description from the
original parameters. A StateBlock side effect can make the cached binding stale
or unknown, but the cached pointer is used only as a map key and is never
dereferenced in the draw callback.

### 2.2.1 Hook mask isolation

`MonitorHookMask` installs hooks one bit at a time. Default `0` means
`MonitorD3D9=1` installs no hooks at all, which is the safe baseline for
isolation. `0x1FFFFF` enables all current hooks including the newer
`SetVertexDeclaration`, `SetSamplerState`, `StateBlock::Apply`,
`SetRenderTarget` and `SetDepthStencilSurface` tracking slots:

```text
bit  0 CreateTexture
bit  1 SetTransform
bit  2 SetViewport
bit  3 SetRenderState
bit  4 SetTexture
bit  5 SetTextureStageState
bit  6 SetScissorRect
bit  7 DrawPrimitive
bit  8 DrawIndexedPrimitive
bit  9 DrawPrimitiveUP
bit 10 DrawIndexedPrimitiveUP
bit 11 SetFVF
bit 12 SetVertexShader
bit 13 SetStreamSource
bit 14 SetIndices
bit 15 SetPixelShader
bit 16 SetVertexDeclaration
bit 17 SetSamplerState
bit 18 StateBlock::Apply
bit 19 SetRenderTarget
bit 20 SetDepthStencilSurface
```

Start with `MonitorHookMask=16` (SetTexture only), then `Mask=128`
(DrawPrimitive only), then add bits one at a time. Each selected hook and its
vtable target address are logged. Hooks call the original COM methods through
typed `STDMETHODCALLTYPE` (`__stdcall`) function pointers; `safetyhook::ccall`
must not be used for D3D9 methods. `0x1FFFFF` enables the full monitor. Older masks remain valid but do not install
the newer tracking hooks.

### 2.3 Experimental fixed-function direct D3D9 UP adapter

By default `MonitorD3D9` is **observation-only**. With explicit
`[UI] ApplyDirect3D=1`, the monitor can replace a **DrawPrimitiveUP** or
**DrawIndexedPrimitiveUP** draw only when all of these are true:

- no Vertex Shader and no Pixel Shader;
- either FVF `XYZRHW | DIFFUSE | TEXn` (n >= 1; additional texture-coordinate sets are ignored) or a Vertex Declaration containing
  `POSITIONT FLOAT4`, `COLOR D3DCOLOR`, `TEXCOORD0 FLOAT2` on stream 0; their
  offsets may differ from 0/16/20 and are converted field-by-field. Extra
  non-color/non-texcoord elements (for example NORMAL/TANGENT) are allowed and
  ignored by the PBR vertex contract;
- vertex stride is at least `sizeof(RwIm2DVertex)` (28 bytes); padded rows are compacted to 28 bytes;
- only texture stage 0 is bound;
- the material identity matches a configured PBR material;
- classification is Confirmed or Probable and a material rule matched;
- not Capture, menu, pause, or another internal draw.

If any check fails, the original Draw executes once. `ApplyDirect3D` is still
default 0 and should only be enabled for controlled testing. Direct
`DrawPrimitive` / `DrawIndexedPrimitive` vertex-buffer draws are not yet
converted.

## 3. Runtime Texture Identity

`TextureIdentityRegistry` records each runtime texture with:

```text
RwTexture* / RwRaster* / IDirect3DTexture9*
Generation ID
TXD name + texture name (when known)
Source path (when known)
Width / Height / D3DFORMAT
Resource hash (file bytes, when a path exists)
Content hash (decoded pixels, when CPU-readable)
First seen draw / last used draw / usage count
```

### 3.1 Creation sources

- TXD textures via existing Im2D/TXD lookup (`NoteTxdTexture`).
- `RwTextureCreate`, `RwTextureRead`, `RwD3D9DDSTextureRead`,
  `RwTextureStreamRead`, `RwTextureSetName`, `RwTextureSetRaster`,
  `RwTextureDestroy` hooks.
- `IDirect3DDevice9::CreateTexture` through the D3D9 monitor.
- Best-effort `D3DXCreateTextureFromFileA/W` and
  `D3DXCreateTextureFromFileExA/W` hooks when a loaded `d3dx9_*.dll` exports
  those functions (6hud-style external DDS mods use the Ex form).

`RwTextureRead` / `RwD3D9DDSTextureRead` / D3DX file loads provide an external
source path. D3D9 textures created manually without a file path can still be
matched by content hash when hashing is possible, or by a manual rule.

### 3.2 Generation and lifetime

- A new generation is allocated whenever a texture record is created or a D3D
  texture pointer is recreated.
- `RwTextureDestroy` removes the relationship between pointer and record.
- Pointer reuse therefore does not silently inherit a previous material.
- Records are never used as permanent material directory names.

### 3.3 Hashing

- **Resource hash** = FNV-1a 64 of the source file bytes, limited to 64 MiB.
- **Content hash** = FNV-1a 64 of dimensions, format and readable pixel data.
- Hashing is cached per generation and attempted at most once.
- Textures larger than `[UI] MaxHashResolution` are not content-hashed.
- **Content hashing is attempted only from load-time hooks** (`RwTextureRead`,
  `RwD3D9DDSTextureRead`, `D3DXCreateTextureFromFileA/W`), never from a
  draw-time resolve. TXD textures and textures created manually by
  `RwTextureCreate`/`CreateTexture` normally have no decoded ContentHash; use
  TXD/name, source path, ResourceHash or a manual rule for those.
- GPU-only/default-pool textures that cannot be locked remain without a content
  hash instead of stalling or reading back during rendering.

### 3.1 UI / non-UI usage statistics

Each tracked texture identity additionally records how it was classified at
draw time:

```text
confirmedUiDraws
probableUiDraws
unknownDraws
nonUiDraws
firstUiDraw
lastUiDraw
```

`UIDraw` identity diagnostics expose:

```text
used=...
ui=...
nonui=...
```

These counters are evidence only; they do not by themselves override material
rules or force a draw replacement.

## 4. PBR Material Registry

### 4.1 Existing TXD materials

Existing directories remain valid:

```text
Materials/
  HUD/
    radar/
      normal.png
      roughness.png
      material.ini
```

They are matched by TXD name + texture name first (priority 1000).

### 4.2 Identity rules in material.ini

Any material folder can add:

```ini
[Identity]
; Multiple aliases are separated by ';' or '|'.
SourcePath=custom_hud/health_bar.dds;custom_hud/health_bar.png
ContentHash=0123456789ABCDEF;ABCDEF0123456789
ResourceHash=1122334455667788
TxdTexture=HUD/radar;HUD/health_alt
Priority=25
Exclude=0
```

Fields:

| Field | Meaning |
|---|---|
| `SourcePath` | Normalized external file path, compared after slash normalization and ASCII case folding. |
| `SourcePathPrefix` | Normalized directory prefix (always ends in `/`); matches all external paths below it. |
| `ResourceHash` | File-byte hash, uppercase 64-bit hex. |
| `ContentHash` | Decoded-pixel hash, uppercase 64-bit hex. |
| `TxdTexture` | Alias in `txd/texture` form. |
| `TxdName` / `TextureName` | Alternative TXD/texture alias pair. |
| `Priority` | The material's priority modifier, -1000..1000. Higher wins. |
| `Exclude` | When set, every key in this material is an exclusion rule. |

Default key priorities are:

```text
TXD name + texture name : 1000
ResourceHash            :  900
SourcePath              :  800
ContentHash             :  700
SourcePathPrefix         :  600
```

`Priority` adds to the default. This allows a manual path/hash rule to override
a TXD rule if desired.

### 4.3 Directory layout for external/hash resources

The project keeps the existing two-level material directory convention. Put the
PBR maps in a normal two-level folder and declare identities in its `material.ini`:

```text
Materials/
  External/
    HealthBar/
      normal.png
      roughness.png
      material.ini
```

```ini
[Identity]
SourcePath=custom_hud/health_bar.dds
ContentHash=0123456789ABCDEF
Priority=25
```

For a hash-keyed resource:

```text
Materials/
  Hash/
    A1B2C3D4/
      normal.png
      roughness.png
      material.ini
```

```ini
[Identity]
ContentHash=A1B2C3D4...
```

This supports:

- multiple external sources mapping to one PBR folder (list values),
- one source mapped by multiple identity types,
- external-path and hash matches without a TXD dictionary,
- manual exclusion without maps (`[Identity] Exclude=1` in an otherwise empty
  material folder),
- manual priority overrides.

### 4.4 Runtime matching order

For a texture identity the registry tests, in order:

1. TXD name + texture name
2. normalized source path
3. resource hash
4. content hash

An exclusion on any candidate key returns no material. Otherwise the candidate
with the highest effective priority wins.

## 5. Texture/Material Data Flow

```text
Draw call
  -> known Im2D path: PBR only after material identity match
  -> D3D9 monitor path: record state/identity/classification
     if ApplyDirect3D=1 AND exact fixed-function UP layout/material:
         PbrRenderer
     otherwise:
         original Draw* remains untouched
  -> TextureIdentityRegistry (pointer + generation + identity fields)
  -> MaterialCatalog::FindByIdentity
```

For Im2D, a valid PBR material can now be selected without requiring an entry in
`TxdRegistry`. The D3D9 monitor only replaces a draw when explicitly enabled,
the draw is a verified fixed-function UP draw, and a material matched; all other
direct draws remain original.

## 6. INI Settings (`[UI]`)

```ini
[UI]
MonitorD3D9=0
TextureIdentity=1
ApplyDirect3D=0
ApplyDirectVertexBuffer=0
RequireBackbufferForDirect=0
UseDefaultMaterial=0
UseDefaultMaterialIm2D=0
MonitorHookMask=0
MinConfidence=55
Log=0
LogConfirmed=1
LogProbable=1
LogUnknown=0
LogNonUI=0
LogTextures=0
LogMaterials=0
MaxLogsPerSecond=4
ContentHash=0
MaxHashResolution=1024
MaxIdentities=4096
```

| Key | Meaning |
|---|---|
| `MonitorD3D9` | Enable the observation-only D3D9 monitor. Default 0. It never replaces Draw calls. |
| `MonitorHookMask` | Bitmask of hooks to install. Default 0 installs no hooks; see the bit map in section 2.2.1. |
| `TextureIdentity` | Install runtime RenderWare texture hooks. |
| `ApplyDirect3D` | Enable the experimental fixed-function direct D3D9 UP adapter. Default 0; only exact verified layout/material cases are replaced. |
| `ApplyDirectVertexBuffer` | Phase 6 experimental: adapt compatible `DrawPrimitive` / `DrawIndexedPrimitive` vertex-buffer draws via CPU-safe lock/copy. Default 0. |
| `RequireBackbufferForDirect` | Reject direct adaptation when target0 is not the main backbuffer or when extra MRT targets are active. Default 0. |
| `UseDefaultMaterial` | Allow compatible direct D3D9 UI with no explicit material match to use the safe default PBR material. Default 0. |
| `UseDefaultMaterialIm2D` | Also allow RenderWare Im2D UI without an explicit material to use the safe default PBR material. Default 0; can change base HUD appearance and cost. |
| `MinConfidence` | Minimum score for `Probable` classification. |
| `Log` | Master inspector log switch. |
| `LogConfirmed/LogProbable/LogUnknown/LogNonUI` | Per-class log filters. With `Log=1`, set only the classes you want. |
| `LogTextures` | Include identity fields (pointer/generation/names/path/size/hashes) in logs. |
| `LogMaterials` | Include matched material/rule information. |
| `MaxLogsPerSecond` | Log throttle. |
| `ContentHash` | Enable load-time-only content/resource hashing. Default 0. |
| `MaxHashResolution` | Maximum width/height that may be content-hashed. |
| `MaxIdentities` | Bound on tracked runtime texture identities. |

## 7. Debug / Inspector Logs

Examples:

```text
UI2D class=Confirmed conf=100 prim=... applied=1 identity={...} material=... key=...
UIDraw id=... class=Probable conf=... draw=up stride=28 decl=1 declLayout=1 ... applied=0 result=unsupported-direct-d3d ...
UIDraw id=... class=Probable conf=... draw=up stride=28 decl=1 declLayout=1 ... applied=1 result=direct-fixed-function-adapter ...
```

`draw=` reports `up`, `indexed-up`, `vb`, or `indexed-vb`. A `UIDraw` with
`applied=1` only occurs when `ApplyDirect3D=1` and every fixed-function layout /
material / state check passed; otherwise `applied=0` is the safe fallback.

The periodic debug frame line now includes:

```text
uiDraws=... confirmed=... probable=... unknown=... nonUi=...
im2d=... matched=... directApplied=... unsupportedDirect=...
```

`Log=0` is the default; no per-draw log is written. When `Log=1`, the per-class
filters provide Probable/Confirmed-only logging. `DescribeIdentity` is included
only when `LogTextures=1`; material information only when `LogMaterials=1`.
Logs are throttled by `MaxLogsPerSecond`.

## 8. Limitations and Unsafe Cases

- Custom vertex/pixel shaders are never replaced. They may be classified and
  logged, but PBR is not forced.
- Direct D3D9 replacement is limited to `DrawPrimitiveUP` /
  `DrawIndexedPrimitiveUP` with the exact fixed-function layout, at least 28-byte stride,
  single stage and no shaders. `DrawPrimitive` / `DrawIndexedPrimitive`
  (vertex buffers) and incompatible declarations remain original.
- Multiple texture stages are not adapted into the PBR base sampler.
- Same texture in two different Draw Calls with different material configurations
  is not supported as a separate rule key yet; identity rules select one material.
  Use different texture paths/hashes or a future explicit context adapter.
- D3D-only textures without a file path may have no usable content hash when the
  pool cannot be locked. Such textures need a path, TXD/name, or manual hash.
- D3DX hooks are best-effort for the loaded `d3dx9_*.dll` exports
  `D3DXCreateTextureFromFileA/W` and `D3DXCreateTextureFromFileExA/W`;
  in-memory loaders and other D3DX entry points are not intercepted.
- A D3DX/plain D3D9 texture used by a direct D3D9 mod (for example 6hud with
  its own vertex shader/vertex declaration) can be identified/logged. It is
  converted only if the exact fixed-function UP layout checks pass and
  `ApplyDirect3D=1`; custom shaders and incompatible declarations remain
  original.
- No full-screen visual inspector is drawn; the inspector is log-based.
- `ContentHash=1` performs one-time readback only from file-load hooks (up to
  `MaxHashResolution`), never from a draw call. It is default 0; enable it only
  if content-hash rules are needed.
- Pointer values are cache keys only; never use them in manual material paths.

## 9. Verification Matrix

| Case | Expected behavior |
|---|---|
| Original HUD TXD | Im2D confirmed; TXD identity; PBR applied. |
| Renamed HUD TXD | Same via TXD+name rule if configured; otherwise manual `SourcePath`/hash rule. |
| Renamed texture inside TXD | Same as above. |
| External PNG/DDS through RwTexture | Runtime identity; path/hash rule; Im2D PBR applied. |
| External through D3DX | Path hook; direct D3D monitor classifies/logs; exact fixed-function UP with material can be PBR when `ApplyDirect3D=1`, otherwise original. |
| Custom 2D not through HUD functions | Im2D confirmed if using RwIm2D; direct D3D classified. |
| Custom shader UI | Classified/logged; never force-replaced. |
| World textures | Monitored as NonUi/Unknown; no material rule normally matches. |
| Particles/screen-space effects | Not automatically replaced unless they are compatible Im2D UI with a material rule. |

Unit tests cover INI parsing, `[Identity]` defaults/aliases, path/hash matching,
exclusion and priority fields. Runtime D3D9/RW hook behavior still requires an
in-game test session; the build environment has no GTA SA process.
