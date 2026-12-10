# Phase 1C Task 1 findings: static-mesh vobs (session 2026-12-10, VobProbe=1)

Logs: `docs/logs/phase1c-probe-session.log`. Snapshots `20261210-103912-480` (outdoor, 270 `#vob` rows) and
`20261210-103926-084` (house interior, 28 rows).

## (a) Render hook
- `zCProgMeshProto` vtable `0x008329CC` (RTTI locator `0x00847D90`); slot 4 = `Render(zTRenderContext&)` at `0x005C9470`,
  thiscall, ends `ret 4`. Verified at install by RTTI name + slot address (class-def names are empty at DLL load).
- `zTRenderContext` dword 1 (+0x04) = the vob (`zCVob`), dword 2 = the world (`oCWorld`), dword 3 = the camera.
- 3600 frames: 216,143 renders (~60 vobs per frame), draws inside: fvf 0x112 336,732 opaque/tested, 20,425 blended.

## (b) Mesh layout (`gothic_d3d12_vobmesh.bin`, 34 meshes)
- Confirmed: positions +0x34/+0x38, normals +0x3C/+0x40, submeshes +0xA4/+0xA8; zCSubMesh stride 0x58 with material +0,
  triangles {ptr,count} +4 (3 x u16 wedge ids), wedges {ptr,count} +0xC (normal f3, uv f2, u16 position, stride 24).
- 7,273 triangles, 0 bad indices, wedge normals length 1.000, uv -6.6..7.6, |pos| <= 3060 (object space).
- Textures look right (MOWOBARREL01, MOMEBRAZIER, NW_CITY_WOOD_01, IT_MUSHROOMS_01, ...).

## (c) Lighting (Classic)
- LIGHTING 1, material diffuse = ambient = 1, emissive 0, AMBIENT render state per vob (outdoor 0x0031302D,
  interior 0x00262618), alpha test off on these rows (ref 176 kept).
- Lights per vob: up to ~5 point lights (type 1, att0 0, att1 0.009, att2 0, range 200..1000) and, outdoors, one
  directional light (type 3, e.g. dir 0.49 -0.48 -0.73). Interior: torch/fire lights (0.81 0.22 0) range 300..400.
- VIEW is identity (the camera is folded into WORLD), so WORLD = object->camera and light positions/directions are in
  camera space of that frame.

## (d) Stream draws from the marker
- All static-visual draws are fvf 0x112 (XYZ|NORMAL|TEX1) DrawIndexedPrimitiveVB; ~6% have real blending (one
  interior mesh draws the same 193 vertices once opaque and once blended: a second pass per submesh material).
- Blended draws are issued inside the visual's render, during the bsp render pass (not deferred to the flush).
