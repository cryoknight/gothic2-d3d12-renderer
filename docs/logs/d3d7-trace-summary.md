# D3D7 trace — what Gothic II (2.6 fix) calls on GOG's wrapper

Session 2026-12-09, ~29 min: intro video, menu, load, outdoors/indoors, inventory, dialogue, video option, quit.
Raw log: `d3d7-trace.log` (last dump = totals over 210 000 frames).

## Objects
- `DirectDrawCreateEx` ×3 (device enumeration + real one), `IDirect3D7` via QI, `CreateDevice(IID_IDirect3DTnLHalDevice)` ×1.
- Cooperative level 0x13 (FULLSCREEN|ALLOWREBOOT|EXCLUSIVE) and 0x08 (NORMAL). `SetDisplayMode 1280x800x32` ×1, `RestoreDisplayMode` ×1.
- `EnumDevices` ×3, `EnumDisplayModes` ×3, `EnumTextureFormats` ×1, `GetCaps`, `GetDeviceIdentifier` ×6, `GetDisplayMode` ×6, `WaitForVerticalBlank` ×1.
- Gamma: `QueryInterface(IID_IDirectDrawGammaControl)` ×1, `SetGammaRamp` ×4.

## Surfaces (385 created)
| caps / flags | what |
|---|---|
| caps 0x2218 (PRIMARY, FLIP, COMPLEX, 3DDEVICE), BACKBUFFERCOUNT | flip chain; back buffer via `GetAttachedSurface`; `Flip(WAIT)` |
| caps 0x24000 (ZBUFFER, VIDEOMEMORY), 24-bit, 1280×800 | depth; `AddAttachedSurface` ×1 |
| caps 0x401008 (TEXTURE, MIPMAP, COMPLEX), caps2 TEXTUREMANAGE, FourCC DXT1 / DXT3, 1–7 mips | textures |
| same, RGB 16-bit, 1 mip (mostly 256²) | 16-bit textures (masks not logged: support 565, 1555, 4444) |
- `GetAttachedSurface(MIPMAP)` ×1006 (mip walk), `EnumAttachedSurfaces` ×2, `GetPixelFormat` ×1, `IsLost` ×34.8M (every draw — must be cheap).
- `Lock` 389 448: flags 0x20 (WRITEONLY? = DDLOCK_WAIT|0x20…) ×383 566 and 0x821 (WAIT|WRITEONLY|NOSYSLOCK) ×5 882; `Unlock` same count. Textures are re-locked and re-filled (surface reuse) → re-upload on every Unlock.
- `Blt(src, DDBLT_WAIT)` ×5 972 (videos / loading screens / copies).

## Draws
| call | FVF | prim | count |
|---|---|---|---|
| DrawPrimitive | 0x1C4 XYZRHW, DIFFUSE, SPECULAR, TEX1 | TRIANGLEFAN | 12.6M |
| DrawIndexedPrimitiveVB | 0x112 XYZ, NORMAL, TEX1 | TRIANGLELIST | 5.6M |
| DrawPrimitiveVB | 0x242 XYZ, DIFFUSE, TEX2 | TRIANGLELIST | 3.4M |
| DrawPrimitiveVB | 0x144 XYZRHW, DIFFUSE, TEX1 | TRIANGLELIST | 1.4M |
| DrawPrimitiveVB | 0x252 XYZ, NORMAL, DIFFUSE, TEX2 | TRIANGLELIST | 15k |
| DrawPrimitiveVB | 0x142 XYZ, DIFFUSE, TEX1 | TRIANGLELIST | 13k |
- Vertex buffers: 356 created (caps 0x10000 = WRITEONLY), `Lock` 6.8M (flags 0x1820 / 0x2820 / 0x2020: DISCARDCONTENTS, NOOVERWRITE, WRITEONLY, NOSYSLOCK), `Optimize` ×138.
- Transforms: WORLD ×15.4M, PROJECTION ×0.8M, TEXTURE0 ×0.7M; **VIEW never set** (identity: the engine folds the camera into WORLD).
- `SetViewport` ×1.7M, `Clear` ×209k, `BeginScene/EndScene` ×216k.

## Fixed-function lighting (must be implemented)
`SetLight` ×10.6M, `LightEnable` ×15.0M, `SetMaterial` ×68; render states LIGHTING (137) 0/1, AMBIENT (139) many colours,
AMBIENTMATERIALSOURCE (147) = 0, COLORVERTEX/others as listed in the raw log.

## Render states used (number: values)
4 TEXTUREPERSPECTIVE 1; 7 ZENABLE 0/1; 9 SHADEMODE 2; 14 ZWRITEENABLE 0/1; 15 ALPHATESTENABLE 0/1; 19 SRCBLEND 2/5/9;
20 DESTBLEND 1/2/3/6; 22 CULLMODE 1/2; 23 ZFUNC 2/4/8; 24 ALPHAREF many; 25 ALPHAFUNC 7; 26 DITHER; 27 ALPHABLENDENABLE;
28 FOGENABLE; 29 SPECULARENABLE 0; 34 FOGCOLOR; 35 FOGTABLEMODE 0/3 (linear); 36/37 FOGSTART/FOGEND (floats);
47 ZBIAS 0/1/16; 48 RANGEFOGENABLE; 60 TEXTUREFACTOR many; 136 CLIPPING; 137 LIGHTING; 139 AMBIENT; 140 FOGVERTEXMODE 0/3; 147 AMBIENTMATERIALSOURCE 0.

## Texture stage states
Stage 0: COLOROP 2/3/4/7/12 (SELECTARG1/2, MODULATE, ADD, BLENDDIFFUSEALPHA); ALPHAOP 1–4; args 0/1/3;
TEXCOORDINDEX 0/1/**0x30000 (CAMERASPACEREFLECTIONVECTOR: env mapping)**; TEXTURETRANSFORMFLAGS 0/2; ADDRESSU/V 1; MAG 2, MIN 2, MIP 3.
Stage 1: COLOROP 1/4 (lightmap modulate), TEXCOORDINDEX 0; stages 2–3: filters only.

## Exit
At quit SHW32.DLL (SmartHeap, Gothic's allocator) raised 7 first-chance access violations; no crash report, and the
DLL detach line was not logged (the process was ended without DllMain detach or after our log closed).
