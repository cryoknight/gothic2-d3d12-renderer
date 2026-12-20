# Phase 1D model probe findings (session 2026-12-16)

Probe: `[Debug] ModelProbe=1`, zCModel Render (vtable 0x83234C slot 4, 0x57A4E0) detour. Dump decoded by
`python tools/modeldump.py system/gothic_d3d12_modeldump.bin <camera.csv>`.

Seen: HUMANS.MDS (hero and every human NPC share this prototype: 34 nodes, 1 soft skin of 420 vertices,
morph meshes on nodes 6 and 21, a rigid ProgMesh on node 22, 1 attached vob), SHEEP.MDS (31 nodes, 1 soft skin
of 389 vertices), BSFIRE_OC.MDS (soft skin of 44 vertices), and many rigid-only models (doors, chests, benches,
anvils, lamps, herbs: zCModel visuals with ProgMesh visuals on nodes and no soft skin).

## zCModelNodeInst (ruling a)
| offset | field |
|---|---|
| 0x00 | parent zCModelNodeInst* (null for the root) |
| 0x04 | zCModelNode* proto (name zSTRING at proto+0x04, text pointer proto+0x0C, length proto+0x10) |
| 0x08 | visual (zCMorphMesh / zCProgMeshProto / null) |
| 0x0C | trafo: parent-relative, row-major 4x4 (translation in column 3). Already current before Render (unchanged by it) |
| 0x4C | trafoObjToCam: written by Render only (stale before it) |

Model-space node matrix = compose(trafo) up the parent chain. trafoObjToCam = C * model-space matrix with one C
per model (spread 4.7e-5), and C = Camera * VobTrafo exactly: the camera position implied by it matches the
recorded camera to 0.00 cm. So **world matrix of node i = VobTrafo(vob+0x3C) * model-space(i)**, computed by us
before calling the original Render.

## Soft-skin weight stream (ruling b)
zCMeshSoftSkin+0xFC points at a packed stream, per vertex in posList order:
`int32 count; count x { float weight; float3 nodeLocalPos; uint8 nodeIndex }` (17-byte entries, no padding).
nodeIndex is an index into the zCModel node list (+0x70). Up to 3 weights per vertex on the human; sums are 1 (±1e-6).
Every entry's local position maps rigidly onto the mesh's bind position (posList) with a solved per-node bind
matrix: residual 0.00002 cm. Skinned position = Σ w · Node_i · local_i (spread between entries at the hero's
pose ≤ 4.6 cm, as expected at joints). The engine never writes skinned positions back: posList is identical
before and after Render, so the 0.1 cm "against the engine's skinned positions" check is replaced by the
consistency checks above.

## Normals (ruling c)
The stream has no normals. posList normals are bind-space. Skin them with the blended rotation of
Node_i · inverse(Bind_i), Bind_i solved once per mesh from the stream (above), then normalise.

## Rigid node visuals vs attached vobs (ruling d)
A node's visual at +0x08 is drawn rigidly with that node's world matrix (weapons in sheaths, chest lids, door
leaves, every rigid-only model). zCModel+0x98 is a zCArray of attached vobs (count at +0xA0); those are ordinary
vobs with their own transforms and stay with the vob path.

## Head (ruling e)
zCMorphMesh (vtable 0x8324D4) sits on a node as its visual; its ProgMesh is at morph+0x34 and the morph
prototype at +0x38. Its vertices are CPU-morphed into that ProgMesh by the engine (expressions, lip sync), so the
head is a rigid node mesh whose positions are re-read when they change. Provisional until Task 4's in-game check.

## Which draws to drop (ruling f)
Every draw a model makes happens inside zCModel::Render. Task 6 drops the stream draws issued while inside the
Render detour of a model g2render covers (not the Render call itself, which also fills trafoObjToCam for others).
