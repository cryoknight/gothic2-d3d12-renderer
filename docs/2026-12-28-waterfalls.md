# Waterfalls (2026-12-28)

The user: "please make waterfalls match new water quality".

- **What they are:** level polygons whose texture starts with `OWODWFALL` or `WATERFALL_A`: solid sheets, see-through sheets, and collars of
  foam at the foot (`…HITSURFACE…`). `…_WATERFALL_SURROUNDING…` and `…MOSS…` are rock and stay as they are.
- **How they travel:** `WorldExtract` puts all of them among the water (`WATER_FALL`, `WATER_SPLASH`). The solid ones also stay in the level mesh,
  marked `WorldMaterial::fall`, for the original water (`[Water] Source=stream`, Vanilla). The game's own see-through sheets are dropped on
  composited frames (`WorldFrameIsFall`); its mist particles stay.
- **Shape (`g2render/falls.cpp`):** cut to 45 cm; each corner knows metres across and down (the texture's jumps removed), the distance to the open
  side, and how far the water has fallen. Where a sheet meets a pool there are drops, and froth on the pool for 3.5 m.
- **Look (`water.hlsl`, `VSFall`, `PSFall`):** strands in four sizes that run at 4.4 to 7.2 m/s, glassy at the lip, white further down, frayed
  sides, light by rays at every corner (sun, moon, lamps, sky). No sheet has a hard edge where it turns away from the camera.
- **Foot (`VSMist`, `PSMist`):** the painted collars are not drawn any more (user: "looks unnatural. Can you replace that with soft particles
  instead?"). About every metre along the foot, 18 soft puffs are thrown up, spread and thin out: 11 billows and 7 wide, thin ones above. Less below
  a low fall. A collar on a ledge, with no pool below, gets them along its lower side. They fade before rock, water and the camera.
- **Pools mirror them:** the falls are drawn first into the picture's copy that the water reads, then over the pools.

Rulings
- Falls are left out of the ray scene: light goes through them. So they throw no shadow, and a ray-traced mirror shows them only when they are in view.
- From under water they are seen only through the surface; their ends below it are not drawn.
- The mist is not in the picture's copy: the pool's surface behind it would show it a second time. So pools mirror the falls without their mist.
- Mist is drawn over all sheets, which write no depth: where one fall stands before the foot of another, the farther one's mist shows on it.
- Froth drifts away in front of a sheet and hardly gathers behind it: seen flat through the mist, it was a pale strip with a hard edge.
- Tied to the Water setting, no setting of their own. This replaces the earlier rulings that kept waterfalls as the game draws them.
