# Decisions and known limits, by stage

Collected from the working notes of each stage. A ruling is a decision taken where plan and design left something open, with what it costs if it was wrong. "Minor (deferred)" is a known flaw that was not fixed.

## Vegetation, grass, previews, glass (1E)

### Rulings

- Task 1: Ruling (a): identity-draw vertices are camera space; vertex count vs ProgMesh not checked - g2render draws the vob's own ProgMesh with the vob trafo plus GPU wind, so the CPU-deformed vertices are never used - cost if wrong: none for drawing; draw-drop must still match by surface.
- Task 1: Ruling (b): engine sway not measured; strengths 0.001..0.5 span 500x, so sway uses sqrt(strength) with kWindAmp = 100 cm (0.001 -> 3 cm, 0.01 -> 10 cm, 0.5 -> 71 cm), and [Wind] Amplitude in the ini scales it - cost if wrong: plants sway more or less than the game's; tunable without a rebuild.
- Task 1: Ruling (c): current head positions = morphMesh+0x38 ProgMesh posList, 152-187 per head, change only while talking; copy every frame (cheap) - cost if wrong: a frozen mouth.
- Task 1: Ruling (d): material read failed, so the face texture comes from the surface the game binds for the head draw, cached per model the first frame; the head stays with the game until that is known - cost if wrong: one frame of game-drawn head per new NPC.
- Task 1: Ruling (e): previews are 70 px cells and a 163 px selected item at 1080p; the plan's 128 px cell would leave the selected item with the game, so cells are 192 px, 10 per row, 100 cells in the 2048 atlas; a preview = non-world-pass draw whose viewport is smaller than the back buffer - cost if wrong: previews >192 px (4K) stay with the game.
- Task 1: Ruling (f): rigid mob models (chests, doors, beds, benches, stoves, anvils...) and sheep parts are still drawn by the game; outside 1E's plan, added to Task 3 as node meshes of non-skinned models - cost if wrong: those stay game-drawn until handled.
- Task 2: Ruling: face texture via zCMorphMesh texAniState +0x40 (reference header) with UpdateTexList, then GetAniTexture as for bodies - supersedes ruling (d)'s surface capture - cost if wrong: a head shows the prototype face; it fails safe to the stream when the call faults.
- Task 2: Ruling: head mesh id = the morph's +0x38 ProgMesh; per-frame positions are expanded per sent vertex (BuildMeshVerts order) since g2render indexes morph positions by vertex id; a head not yet sent does not hold back the body - cost if wrong: a head drawn by the game on a g2render body for a few frames.
- Task 2: Ruling: head positions read after the original Render (the engine morphs inside Render), not in RecordModel - cost if wrong: none; a model without positions this frame keeps its head with the game.
- Task 3: Ruling: no MeshRecord minY/maxY - g2render computes each mesh's height range from its vertices at load (Task 4), so the mesh record layout is unchanged - cost if wrong: none (same data, one pass over vertices at load).
- Task 3: Ruling: a wind vob's world comes from zCVob +0x3C and is rejected unless its bottom row is (0,0,0,1); wind = strength only for mode != 0 and 0 < strength < 100 - cost if wrong: such a plant stays with the game.
- Task 3: Ruling: [Vegetation] Source defaults to stream until Task 8 acceptance (as 1D did) - cost if wrong: none.
- Task 3: Ruling: rigid mob models (ruling f) need the reason first: Probe1E now logs why each model stays with the game; the fix becomes Task 3b after the next session - cost if wrong: mobs stay game-drawn a little longer.
- Task 4: Ruling: the sent wind is sqrt(engine strength) * [Wind] Amplitude (hook side), the shader uses it linearly; test_wind_top_bounded allows 2% over kWindAmp*wind for the vertical drop (1.1%) - cost if wrong: none for the bound; amplitude tunable.
- Task 4: Ruling: the bend is added in world space after the world matrix (height from object space), the normal tilted in world space; time = g2render's own clock wrapped at 10000 s, per instance in a new float4 after the lights (vobs.hlsl only; models.hlsl layout unchanged) - cost if wrong: a one-frame jump in sway every 2.8 hours.
- Task 3b: Ruling: no mob fix task - wind session (docs/logs/phase1e-wind-session.log) shows game-kept model draws ~1.2/frame in town (4185-4535 per 3600 frames vs 196384 left to g2render); each mob's 'meshes not all sent' reason and kept-draw line is logged once (deduped) on its first frame before its async mesh send lands, so rigid mobs (benches, beds, chests, doors) are already drawn by g2render via the 1D rigid-node path - cost if wrong: some furniture stays game-drawn until 1G, no visual difference
- Task 5: Ruling: kG2MaxPreviews 100 (not 256) with 192 px cells, 10 per row in the 2048 atlas - matches Task 1 ruling (e); 100 > 41 seen - cost if wrong: a screen with >100 items keeps the rest on the stream
- Task 5: Ruling: preview lights are in item-camera space and objToView stands in for world (viewProj = proj) - one vob shader serves both - cost if wrong: Task 6 must send lights in that space
- Task 5: Ruling: preview atlas is optional on both sides (open/create failure logs and leaves items to the stream) - cost: none
- Task 5: Ruling: 'vobs: swaying plants per frame' log added without a test (diagnostic only; user could not recall seeing sway)
- Task 6: Ruling: one PreviewFrameNote returning Stream/Quad/Drop replaces the brief's Note+Replace pair - same decision, one call per draw - cost: none
- Task 6: Ruling: the quad itself (rd::BlitPremultiplied) is not unit-tested; the Note/Commit/Cover logic is (test_rd) - GPU blend path checked in game - cost if wrong: items look wrong, Source=stream restores
- Task 6: Ruling: no 'g2render-preview' snapshot label - snapshot frames are forced stream frames, so no preview is ever replaced in one - cost: none
- Task 6: Ruling: previews need the atlas: the d3d7 path skips previews when rd::WorldPreview() is null so no item is half-dropped - cost: none
- Task 6: Ruling: objToView = the draw's WORLD (engine folds the camera in, lights already camera space) - matches vob_frame's finding
- Task 6: Ruling: preview key is (vob, visual, viewport x, y) - user found selected items invisible (same vob drawn again at 163 px was dropped as a submesh) - test_preview_same_item_in_two_viewports RED->GREEN
- Task 3c (user 2026-12-21: 'make sure g2render draws EVERYTHING'): Ruling: 1E also takes over (a) vobs of the late poly flush, (b) extra morph meshes (skull staff), (c) a census log of every 3D draw the game still makes by reason; sky/particles/water stay in 1G/1H/1F - cost: 1E grows
- Task 3c: (b) done: extra morph meshes - test_ensure_collects_extra_morphs, test_extra_morph_positions_reach_the_instance, test_extra_morph_drawn_with_its_positions RED->GREEN; Ruling: up to 3 extra per model, the rest stay with the stream - cost: a 5th animated part would stay game-drawn
- Session 2026-12-21 19:28: no stall (g2render GPU avg 1.5 ms, 280 MB VRAM); skull staff shards; unmarked trees still. Ruling: morph positions (head and extras) are used only while the mesh builds to the same vertex/index/part counts as sent, else that part is left to the game and logged once - cost: a morph whose layout changes stays game-drawn. Ruling: vegetation with no level wind gets a default by visual name (trees/firs 0.05, bushes/ferns/plants/grass 0.02 engine strength; stumps/trunks/logs/roots/dead none) - user wants all trees to sway; cost: a non-plant name match sways.
- Alt-tab crash 2026-12-22: Ruling: the event loop's GetForegroundWindow (ret 0x50553B) is told the game is in front, d3d12 mode only - it ended the mode flip/rebuild loop at its source - cost if wrong: the game's background handling (sound mute, minimise) no longer runs on alt-tab. Suite green. In-game check pending.
- Trees (user 2026-12-22, all weapons confirmed good): Finding: the still trees are level-mesh polygons (NW_NATURE_TREE_04 / BARK_04 ...), not vobs. Ruling: WorldVertex.lmIndex (unused by g2render) became the tree index; WorldTree table in the blob; IPC version 9; engine strength 0.3 for trees, 0.02 without a trunk or under 3 m; bark without leaves still - cost if wrong: a wooden beam near leaves could sway. Checked on the real dump: 1158 trees, 39 of 754140 shared vertices torn. RED (grouping and shader off) -> GREEN.
- Task 7: Ruling: ground names containing DECAL, SPITZEN or TRANS, and textures with alpha, never grow grass; lightmapped (indoor) ground neither - they are strips, blades or floors - cost: a few bare transition strips.
- Task 7: Ruling: grass wind is 0.1 (10 cm at the tip), not the plan's 0.5 - blades are only 38 cm high - cost: grass may look too calm.
- Task 7: Ruling: tests and code were written together, so only the draw test was seen failing (texture sent before the world load, a test fault) - cost: weaker proof for the other clutter tests.
- Task 7: Ruling: grass radius default 120 m with distance thinning (user: farther, no visible fade-in); Grass Distance slider recorded for the Phase 2 settings screen - cost: far meadows are sparser than near ones.
- User 2026-12-22: "test it yourself ... keep going until everything is completed. I will do a pass at the end"; "visually test all the updates yourself and judge it as a professional game designer and 3d artist". Ruling: no per-stage user sessions; an in-process debug test mode loads a save and takes snapshots, no keystrokes sent; merges and pushes still asked for - cost: the game window appears while I test.
- Task 8: Ruling: fading objects are drawn with a depth prepass, then blended - no inner faces show through - cost if wrong: a fade looks slightly different from the original.
- Task 8: Ruling: glass on held items and in inventory previews stays with the game for now - rare - cost if wrong: that glass misses g2render's lighting.
- Task 8: Ruling: reflections use the fog/sky colour instead of the game's reflection texture - cost if wrong: shiny items look different from the original.
- Task 8: Ruling: leaf cards (alpha-tested parts) are lit on the side seen - fixes black foliage - cost if wrong: foliage slightly brighter than the original.
- Task 8: Finding: that fix first froze the game: the engine holds its texture flag 0x9FC9F8 during Flip, so a load from inside Flip waits for itself. Ruling: load one per frame at the start of zCBspTree::Render - cost: up to 2.4 ms on a frame in the first seconds after a load. Never call engine texture code from Present.
- Task 8: Ruling: lightmapped (indoor) surfaces fog to 0.3 x the fog colour, at any distance - far doorways glowed like the sky - cost if wrong: long caves look darker far away.
- Task 8: Ruling: grass colour cooler, with 18 m patches - the monastery lawn was uniformly yellow - cost: none.
- Final: Ruling: finding 6 (STREET matches TREE) fixed in the same pass although Minor - one line, a swaying street lamp would look absurd - cost if wrong: none.
- Final: fixed 4 faint objects cut holes in water - test_nearly_gone_vob_leaves_depth_alone RED->GREEN. Ruling: depth is written only up to 50% transparency - cost if wrong: effects behind a half-faded tree show through it.
- Final: Ruling: declined - engine offsets, looks, alt-tab: checked by disassembly, by pictures, and by the user's 2026-12-22 session - cost if wrong: found in the user's final pass.

### Known flaws, not fixed

- none

## Particles, fire, lamp light (1H)

### Rulings

- Ruling: effects are caught at the Direct3D layer, one frame late — covers every effect class with the game's exact look — a fast effect trails by one frame
- Ruling: a draw is dropped only if caught, composited and its texture was sent — no gaps or doubles — first frames of an effect come from the game
- Ruling: only true billboards get the soft edge — flat decals would vanish — some effects keep hard edges
- Ruling: the level pass hides backs of polygons as the game does — waterfalls are modelled twice — a polygon only visible from behind disappears, as in the original
- Ruling: the game's two-texture passes on solid level polygons are dropped — they covered g2render's effects — detail/shine missing on those
- Ruling: sunless materials keep constant light — stained glass went dark at night — none known
- Ruling: engine lights light the level per pixel without shadows until Phase 3 — night town looked dead — light leaks through walls
- Ruling: vob bookkeeping hooks are installed even with [Debug] EngineProbe=0 — the light list needs them — a small cost per level load
- Ruling: glow factor 2.0, judged by eye — 0.25 was invisible — may be too strong on large spells
- Final: Ruling: without a sky the game draws its effects - g2render's picture has holes there - under water effects keep the old look until 1F
- Final: Ruling: switched-off lights (Light_Info bit 0x20) not treated - every one of 3404 lights has it set - a triggered light might keep shining

### Known flaws, not fixed

- Final: minor (deferred): one-frame gap at the effect limit; a texture g2render refuses makes its effect invisible; NaN y in the light grid; EffectDraw read several times from shared memory; sent-texture set rebuilt every frame

## Water (1F)

### Rulings

- Ruling: tonemap applies to g2render-drawn parts only until 1D/1G/1H (plan header) - cost: slight contrast difference vs game-drawn characters/sky meanwhile
- Task 1: Ruling: underwater detection by our own test (camera below the extracted water surface under it), no engine call (GetUnderwaterFX / FindFloorWaterCeiling) - fewer engine calls, works the same for modern fog - cost: a water body the extraction misses would not trigger the underwater view
- Task 1: Ruling: stream water draws identified in Task 7 by the water materials' texture pointers (texture ids are zCTexture*) - cost: a water texture also used on a non-water surface would drop that surface too
- Task 1: Ruling: (a) water = matGroup 5 (4 materials in Khorinis), all alpha 2 - cost: a water material in another world with a different group would stay on the stream
- Task 1: Ruling: (b) no texture flow on any water; sea waves sized from the material (amp 30, grid 500); river kind unused - cost: none until a world has flowing water
- Task 1: Ruling: waterfalls (OWODWFALL_*, group 0) stay on the stream in 1F and move with 1H effects - cost: waterfalls keep the old look until then
- Task 1: Ruling: water body kind: sea = wave mode != 0 or extent > 100 m; pond < 20 m; else lake - cost: a large swamp lake could be classed as sea (bigger waves)
- Task 2: Ruling: water region lives inside the world blob under WorldHeader (not a separate WaterHeader) - one worldSeq covers both, so stale water can never pair with a new world - cost: none; WorldHeader grows to 120 bytes (IPC v3)
- Task 2: Ruling: bodies = polygons of one material sharing a vertex position (1 cm grid) - cost: two lakes touching at one vertex merge into one body
- Paused after Task 3 (user 2026-12-16: 'follow the rest of the plan first, then do water once all that is done'): stage order 1D characters, 1E vegetation, then resume this plan at Task 4. Ruling: phase1d branches off phase1f HEAD so it carries the HDR foundation - cost: 1D merges carry Tasks 1-3 of this plan with them
- Task 1: Ruling (revised 2026-12-16, user: 'there are some small rivers in the game'): the probe saw the whole world's water at load and none has texture flow, so rivers share the lake/swamp materials - on resume, Task 4 classifies river bodies by shape (length/width > 4 or surface height range > 1 m) and takes flow along the long axis downhill - cost: a long narrow lake would get a gentle current
- Resumed 2026-12-23 on branch phase1f-water off master (after 1H). Ruling: one water module instead of water/spray/post files; whole-frame fallback stays the game's picture (as sky and effects), not the last image - a missed frame shows the game's water once; waves tested through rendered pixels, no CPU twins
- Ruling: water back faces culled as the level's - the level has undersides of its own - water without an underside is invisible from below
- Ruling: ripples from a noise texture, not sines - sines showed a lattice - the pattern repeats every 64 bumps
- Ruling: spray only on shores steeper than ~24 degrees - on beaches it looked like smoke - no spray on flat beaches
- Ruling: water needs [Sky] Source=engine - it mirrors g2render's sky - with the game's sky the water is the game's too
- Ruling: open air's fog colour is remembered from the last frame that showed any - costs: in a cave of an outdoor level, far objects get a trace of that colour

### Known flaws, not fixed

- Final: minor (deferred): 5 water jumps once an hour; 6 no fallback to the game's water if g2render cannot make its own; 8 shared memory read again after the torn-copy check; 9 atan2(0,0) looking straight down; 10 possible cracks at swell T-junctions; 11 a water setup failure disables g2render; broken-pixel test samples few pixels

## DLSS, FSR, frame generation, settings screen (Phase 2)

### Rulings

- Ruling: SDK files come from the user's Drakan project (DLSS 310.9.16, FidelityFX loader and frame generation) and the FSR upscaler DLL (4.1.1, AMD-signed) from a game installed on this PC; third_party/ is git-ignored - cost if wrong: another PC must fetch the SDKs itself (README)
- Task 2: Ruling: a short gap in frames is not a history cut (the motion is against the last frame really drawn, a reset would shimmer) - costs: after a hitch up to 8 frames a little smearing
- Task 2: Ruling: sky, water and other pixels without own solid motion get the camera's motion from one pass over the depth instead of writing it in their own shaders - fewer targets in every pass - cost if wrong: waves and clouds move without being tracked (water carries a reactive value of 0.25)
- Task 2: Ruling: a character whose previous bone data has already been overwritten (3-frame ring) uses its previous place with the present bones - cost if wrong: one frame of slightly wrong limb motion
- Task 2: Ruling: the motion picture is only made when an upscaler or frame generation asks for it (WantMotion) - cost: none visible
- Task 3: Ruling: the edge test measures a camera turn, not a flat shape sliding over an endless void (DLSS lets go of the latter; motion and jitter shown right by the former) - cost if wrong: smearing on some moving objects
- Task 3: Ruling: default Mode=auto, Quality=native (DLAA, else FSR native): the PC has time to spare, so the picture gains and nothing gets softer - cost: about 1-2 ms of the graphics card per frame on slower PCs
- Task 3: Ruling: DLSS chooses its own model; L and M looked the same in the town and were worse on the flat test scene - cost: one ini key to change it
- Task 3: Ruling: drawing tests wait up to 1 s for the fake g2render, only the lateness tests keep 20 ms (one run failed because the graphics card was busy) - cost: none in the game
- Task 4: Ruling: ddraw.dll presents both pictures itself from a thread of its own (no DLSS-G/FFX swap chain) - keeps the 32-bit side free of the libraries - cost if wrong: a presenting stall delays the next frame (bounded 5 s)
- Task 4: Ruling: frame generation off by default, needs the player's choice - this PC reaches the refresh rate alone and it adds half a frame of delay - cost: people must find the switch
- Task 4: Ruling: FSR needs ffxConfigure with NO_SWAPCHAIN_CONTEXT_NOTIFY, else it returns the current picture (measured 355.5 instead of 335.5); the user's Drakan wrapper leaves it out - tell them
- Task 5: Ruling: the menu art is read from the player's own archives when F10 is first pressed - no engine addresses, nothing of the game in the repo - cost: other archive layouts (mods with ZIP) give no screen, the ini still works
- Task 5: Ruling: the game is not paused while the screen is open, so that changes show in the living scene - cost: an enemy can hit the player meanwhile
- Task 5: Ruling: changes are written one second after the last one and on closing

### Known flaws, not fixed

- Final: minor (deferred): depth for the game's own 3D draws carries the jitter

## Ray-traced light (Phase 3)

### Rulings

- Task 1: Ruling: one bottom level for the whole level instead of 100 m cells - nothing of it streams or moves, one structure traces faster - cost if wrong: one long build (some 10 ms) after a load
- Task 1: Ruling: characters rebuilt each frame (fast build) instead of refitted; rigid parts are instances of their mesh - simpler, no drift when armour changes - cost if wrong: some graphics card time
- Task 1: Ruling: fixed on master and pushed, found on the way: black picture after a change of the upscaling quality (787732f) - Phase 2's tours never changed it while playing
- Task 2: Ruling: the ray scene is built before the solid passes, not after - a failed build can then still be drawn with the present light - cost if wrong: none seen
- Task 2: Ruling: "picture without ray tracing unchanged" is proven by identical compiled shaders (the new ones are variants of the same files) plus the existing pixel tests - cost if wrong: a changed picture with Enable=0
- Task 3: Ruling: light is summed in linear terms and encoded once (power 1/2.2) when multiplied with the texture; the scene stays in the present colour space so sky, water, fog and effects are untouched - cost if wrong: brightness balance to retune
- Task 3: Ruling: a lamp's own fixture must not shade it, so objects within 35 cm of a light do not block it; the level does up to 2 cm, or wall torches would shine through their wall - cost if wrong: lamps built into the level mesh are dark
- Task 3: Ruling: a flame is a level object whose particle effect has a texture named FIRE, FLAME, TORCH or CANDLE; without a light within 2 m it gets a warm one of 5 m range - measured: every flame seen in the town, monastery and start area has the game's own light about 60 cm away - cost if wrong: an odd effect glows warm
- Task 3: Ruling: objects within 100 m that the engine did not draw go to g2render for the rays only (VOB_RAYS_ONLY); characters stay known without a time limit within 30 m until the engine removes them - cost if wrong: a shadow of something invisible
- Task 3: Ruling: the game's round blob shadows (effects that only darken) are left out with ray-traced light - cost if wrong: blood and other dark marks laid the same way vanish too
- Task 4: Ruling: probes stand at 0.37/0.43/0.31 of a cell, a place no probe sees counts as unknown (dark) instead of taking the nearest ones' light, and nothing is assumed before the far grid exists - no daylight in caves - cost if wrong: a nook too dark
- Task 4: Ruling: hits use the texture's 1.8th power, at most 0.85, as their own colour - cost if wrong: rooms a little too bright or dull
- Task 4: Ruling: the corner of a room with walls of no thickness may keep 2 % daylight (test limit 0.03 there) - real walls have rock or another wall behind them - cost if wrong: faint light in thin huts' corners
- Task 4: Ruling: g2render comes back from a pause once it answers within its deadline, even if the game drew more frames meanwhile - cost if wrong: a short stutter on return
- Task 5: Ruling: a pixel on a shadow's edge may waver by 3 % (all others 1 %) - cost if wrong: a faint shimmer along edges
- Task 5: Ruling: history is not fed from the space filter (plain temporal mean of 32 frames, clamped to what the neighbours show) - cost if wrong: a little more noise just after a surface comes into view
- Task 5: Ruling: lamps and points on them are chosen by an even sequence, two picks half the choice apart, instead of pure chance - cost if wrong: patterns in soft shadows
- Task 6: Ruling: only effects blended by their alpha take the room's light, additive ones shine by themselves - cost if wrong: a blended flame or spell gets darker (not under a fifth)
- Task 6: Ruling: effects are lit per vertex, glass and water per pixel, with one hard shadow ray each, since nothing smooths them afterwards - cost if wrong: hard shadow edges on water and glass
- Task 6: Ruling: low quality mirrors only what the screen shows; reflected places take lamps without shadows - cost if wrong: a mirrored room a little too bright
- Task 6: Ruling: default quality is medium; the IPC version stays 22 since the packet layout is unchanged - cost if wrong: none seen
- Task 6: Ruling: under water the sky state keeps its directions with on = 0, so daylight goes on but no sky is drawn - cost if wrong: none seen; without it the land went dark while diving
- Task 6: Ruling: the least light anywhere is 0.022 (was 0.010) and night sky and moon are about half as bright again - the temple and the monastery at night were too dark to play; the glass test's limit moved from 40 to 50 with it (measured 46) - cost if wrong: caves less black than one may like
- Task 7: Ruling: lamps are 2.4 times the game's own strength in linear light and carry a little further, still 0 at their range - the tavern was dull next to the original, which adds lamps in display values - cost if wrong: rooms with many lamps too bright
- Final: Ruling: blob shadows and blood marks left out with rays - real shadows replace the first - cost: blood marks missing on the ground
- Final: Ruling: one hard shadow ray on water and glass - cost: sharp shadow edges there
- Final: Ruling: brightness values stay as judged by eye - cost: may be too dark or bright for the player's taste
- Final: Ruling: one structure for the level, characters rebuilt each frame - cost: more work per frame in crowds
- Final: Ruling: lamps built into the level mesh stay dark - cost: a lamp without a flame or light gives none
- Final: Ruling: light settles 2-3 s after a load - cost: visible brightening indoors
- Final: Ruling: a structure failure turns rays off until restart - cost: baked light until then
- Final: Ruling: characters out of view beyond 30 m cast no shadow, known ones near the camera are kept - cost: a missing or stale shadow
- Final: Ruling: 8192 instances, objects out of view leave the ray scene at 100 m - cost: long shadows of far objects may vanish
- Final: Ruling: directions and rain are carried under water also with Enable=0; fading objects trace in the depth pass too - cost: a little time
- Final: Ruling: cost of fights and spells not measured - cost: may be slow there

### Known flaws, not fixed

- Final: minor (deferred): Enable=0 still allocates ray targets; character shadows switch at 50 m, fading objects at 0.5; light grid list may overflow; small steps from LampsOn threshold; replaced structures kept until the next level, unlimited log lines when memory runs out; no test for switching Enable/quality while running

## High-Detail Models: the firs (Phase 4B)

### Rulings

- Pack textures get numbers ending in binary 10 - addresses of the game's own textures never do - no cost
- Shadow rays start 10-12 cm outside detailed surfaces and meet the original simple tree - cost: small light specks on trunks
- Triangles per version at most 32,000 / 8,000 / 4,000 / 900 for one tree, 60,000 / 26,000 / 9,000 / 3,600 for a grove of nine; the plan had less for the far ones, which looked thin - cost: more triangles far away, no measurable time
- The farthest version uses large twigs instead of picture cards - cost: none seen
- A version may be 12 / 12 / 15 / 25 % narrower than the original - cost: slightly slimmer far crowns
- A fir that matches no model exactly gets one of the same height and reach (user, 2026-12-23) - cost: its branches differ from the original's
- With `[Vegetation] Source=stream` the level's own firs stay as they are; only firs that are separate objects are detailed - cost: old and new firs side by side with that setting
- g2render ends at once when the game is gone, without giving anything back - Windows does that - cost: none

### Known flaws, not fixed

- Minor (deferred): with the switch off, the tree triangles stay in memory for the level (about 15 MB in Khorinis) once a pack is there; the tests leave small `g2hd_test_*` folders in %TEMP%; an unmatched fir among broad-leaved trees keeps its old trunk beside the new one; Steam or Store installs of Blender are not found
- Not looked at in the game: the Valley of Mines

## High-Detail Models: textures (Phase 4C)

### Rulings

- no roughness map, though the design names one - the game's textures hold no such information and a guessed one would shine wrongly - cost: wet or metal surfaces do not glint more than before.
- relief at half the size of the enlarged picture, BC5 - saves 0.6 GB video memory/disk per 3 GB, bumps are broader than the grain anyway - cost: slightly softer bumps very close.
- pictures with holes (leaves, grass) get no relief - their light comes from both sides - cost: flat leaves as before.
- the original's differences are put back at full sharpness (not blurred) - the upscaler smooths grain away - cost: a little of the original's compression noise stays.
- the relief's direction goes into a target of its own and is applied when light and textures are put together, estimated from sun, moon, lamps and probes against the smoothed light - bumps in the traced light would be smoothed away or add noise - cost: where a shadow edge crosses a bump the estimate is off a little.
- see-through and fading objects lit by rays take no relief - rare, and drawn after the picture is lit - cost: a fading barrel is flat for that moment.
- lamps and sun rays do not see the bumps themselves (no tiny shadows, no bounced light from them) though the design says rays react - cost: none visible at this scale.
- brightness guard on a batch's median, not on each picture - one odd texture (a net of holes) must not stop the run - cost: a single badly enlarged picture is only corrected, not reported.
- The scattered grass keeps the game's own textures: enlarged, lawns looked like a flat carpet - cost: single blades close by stay blurry
- Relief 1.8 times as strong as made - by eye - cost: may be too much on some texture
- When memory is short a texture 1.5 times as far away plus 10 m gives way to a nearer one - cost: none seen

### Known flaws, not fixed

- Minor (deferred): a damaged relief is left out without a line in the log

## Phase 4D: rounded shapes (2026-12-23)
- The graphics card divides the triangles while drawing, instead of finer meshes on disk: no files, no distance versions, nothing to pop. Cost if wrong: the hull and domain shaders have to go and meshes be made beforehand.
- Not rounded: the level, leaves, see-through and fading things. Edges stay sharp by angle, by shading, beside much narrower faces, and where long strips meet; no list of names was needed so far.
- Rays keep meeting the original meshes. Cost if wrong: shadows with corners from round things.
- Details, known flaws and what was not checked: docs/phase4d-acceptance.md.

## Phase 4E, group 1 (big broad-leaved trees)
- Kinds of level trees are told apart by four leaf textures. By size, a crown is replaced only on a trunk of its own whose leaf and bark areas are
  like the maple's; about 5 % of Khorinis' crown triangles (other kinds of tree, pieces without a trunk) stay as they were.
- Leaves and thin branches of detailed trees thin out from 3.2 m to 0.8 m in front of the camera; trunks do not.
- Details and what was not checked: `phase4e1-acceptance.md`.

## Phase 4E, group 2 (bushes, small trees, ferns)
- Only objects are replaced; bushes and ferns in the level mesh keep their shape, so do hanging and water plants and those of the Valley of Mines and Jharkendar.
- Leaves of plants lower than 6 m stay whole until 0.8 m before the camera.
- Details and what was not checked: `phase4e2-acceptance.md`.

## Phase 4E, group 3 (rocks, stumps, logs)
- The game's shape, roughened outwards only (1 cm where one can stand, up to 22 cm on steep sides), in the game's own texture. Rock that is part of the level stays.
- Details and what was not checked: `phase4e3-acceptance.md`.

## Phase 4E, group 4 (runes, scrolls, books)
- Only runes, scrolls and books get new shapes; weapons and all other items keep the rounded shapes of 4D. Cost if wrong: weapons stay plainer than they could be.
- Inventory pictures hide the far side of solid items, as the game does. Cost if wrong: a single-sided item could vanish when seen from behind.

## Phase 4E, group 5 (barrels and crates)
- Barrels and crates, single and in stacks; broken ones, the weapon barrel and OC_BARREL_V2 keep the rounded shapes of 4D. Cost if wrong: those look simpler next to the new ones.
- A model that a mod has changed keeps the game's shape. Cost if wrong: none but the missing detail.
- Details and what was not checked: `phase4e5-acceptance.md`.

## Phase 4E, group 6 (market stalls, firewood, see-through textures)
- What lies on the four stalls gets bodies, the firewood stack gets log ends. The earlier choice to leave some models as they are is withdrawn: the user wants a detailed version of every model.
- Textures in which hardly anything is solid keep the game's transparency as it is. Cost if wrong: a cobweb looks a little thinner.
- Spider webs (2026-12-28): drawn thread by thread on soft sheets, two behind each other, blended (tools/hd/web.py). The leaves and roots called "caveweb" are none. Cost if wrong: a web that touches no wall fades out in the air, as the game's ends there.
- Cobwebs that the game draws as flat decals (most of them) get the same threads: `g2render/webs.cpp` knows their seven pictures by a CRC of the 32 x 32 level (effects have no names), `effects.hlsl: Web` shows two bulging sheets by parallax and ends them unevenly. They take the light of their place, but never less than 0.75 of the game's fixed brightness (0.3 with rays alone): lit by the cave alone they could not be seen. Part of High-Detail Models; fades with the picture's share. The game adds most of them by colour alone, so the threads' colour is multiplied by their cover.
- Details and what was not checked: `phase4e6-acceptance.md`.

## Phase 4E, group 7 (weapons, arrows, bolts)
- All weapons are rebuilt from their parts; group 4's choice to leave them is withdrawn. Their outer size stays within 1.6 cm of the game's, so sheaths, hands and effects still fit. Cost if wrong: a weapon looks a little rounder than intended.
- The glow overlays of the skull sword stay as the game has them. Cost if wrong: none seen; they are effects.
- Details and what was not checked: `phase4e7-acceptance.md`.

## 4E group 8: wood, first part
- Ruling: boards are cut only along painted seams that run the length of a piece; pieces with painted iron stay whole - cost: the common town table changes little.
- Ruling: furniture keeps the game's surface and gets doors, handles, straps and books on it, at most .5 cm on what looks up - cost: panels are raised, never sunk in.
- Ruling: twisted walkways stay the game's - cost: mine bridges only get new posts.
- Ruling: broadcasts of the game skip windows that do not answer within 200 ms - cost: a program that is slow misses a message only Gothic's launcher parts use.

## Phase 4E9: g2render started again; bevelled furniture, curtains, grass (2026-12-24)
- g2render that ends, loses its graphics device or leaves a frame unanswered for 20 s of play is replaced: the first at once, later ones after 0.5, 1, 2, 4, 8 s, then no more; one that ran a minute starts the count anew. The level is sent again from shared memory. Measured in the town: new process with the next frame, its picture back after about 4 s, of which 2.4 s are DLSS and FSR starting; the game draws meanwhile. Cost if wrong: a short change of picture, at most six times in a row.
- A g2render that says its version does not fit is not started again. Its last log is kept as g2render-before.log.
- Furniture that carries doors, straps or books: rounding bent its sides and swallowed them, so it was left flat. Now only its edges are rounded (`tools/hd/bevel.py`): 1.6 cm on sharp ones, up to 14 cm on blunt corners; sides stay in place, fittings go along. 14 models. Cost if wrong: a corner looks up to 1.2 cm narrower than the game's.
- Effects fade out at the water's surface as at a wall (the depth kept right after the water is what they read) - cost: smoke and foam lying on water are softer there.
- `tools/hd/worn.py`: 201 models that are shaped well enough get worn edges only; round pieces are bent as g2render does, open sheets stay. A model may move by 4 % of its size at most - cost: flat stones and signs change little.
- Not worn: hidden doors and secret walls (edges would give them away), crystals and the troll tooth (they lose their points), the blank rune, spike traps, ship hulls, editor marks, and the magic door (its game file holds invalid numbers). They keep the game's shape until they get a treatment of their own.
- A model whose game file holds invalid numbers is never put into the pack.
- What the game still draws itself in shallow water (a fading character, something whose texture is not sent yet) is cut off at the surface, although the water is see-through there - before, it showed on top of it without the water's colour.
- A new g2render has 120 s until it has drawn the level once, then 20 s per frame; one that hangs before it reports counts as silent as well. Of several failures in a row the first log is kept, and the reason goes into gothic_d3d12.log.
- A picture that cannot be read (a mod's) costs only the models that use it; before, the whole build stopped.

## Phase 4E10: plants
- A leaf whose two sides have different pictures shows the brighter one from both sides.
- Wheat, tufts and ivy have pictures of our own in the colours of the game's; curved plants keep the game's.
- The bushes and crowns are fuller than the flat originals, with the same outline.

## Phase 4E11: everything else that does not move
- One rule for most of the 442 models; square things (fireplaces, tablets, chests) change little - their sharper pictures already do most.
- The honey pot keeps the game's shape: bent, its layers of cloth show through each other.
- The bare bushes are branches instead of a flat black picture, and lighter in colour.
- The coil of rope has about 20,000 triangles up close and the game's own shape far away.
- Secrets, crystals, spikes and wrecks keep the game's shape. This is the exception to "leave no model unchanged".
- Trees are as full as the game's, measured (`cover.py`), even where a looser crown would be more natural.

## Fur
- Hair is real geometry on the game's bodies, coloured by the game's own pictures; claws, horns and buckles stay bare.
- It thins out from 4.5 m and is gone at 25 m. It throws no shadow of its own.

## Windows
- The action key opens and closes shutters and curtains (no new key): only when the game has nothing in focus.
- A window opened or closed by hand goes back to the clock at the next morning or evening, and is not saved.
- Each window opens its own side of the wall only; characters and arrows still meet the closed wall.
- Stained glass stays stained; windows cut off by a wall's edge stay painted.
- Stiff parts of jointed models are named after a checksum of their corners, because the game sends them without a name; a mod's changed part simply keeps its own look.
- Hair (group 15): strands per head shape and a map per face picture, joined on the graphics card, instead of strands for each pair of the two.
- Waterfalls (2026-12-28): drawn as water by g2render, tied to the Water setting; replaces the rulings above that left them to the game (docs/2026-12-28-waterfalls.md).
- Cauldrons (2026-12-28): using one puts its fire out or lights it; broth is see-through and steams; no setting, not in Vanilla mode (docs/2026-12-28-cauldrons.md).
- 2026-12-28, experience (user: a slider 1 to 10, default 5): the scripts' code is patched in memory (`src/experience.cpp`), not on disk, so it changes at once and "verify files" cannot undo it. B_GivePlayerXP jumps to a stub in the DLL, which works because the interpreter adds a jump's target to the code's address without a bounds check. A file already patched by `tools/xp_patch.py` is recognised and its number is bypassed, never multiplied twice. Scripts of a mod with another B_GivePlayerXP are left alone, and the row says so.
- 2026-12-28, round towers (user: "make all the towers that look like Xardas' tower more rounded"): `g2render/towers.cpp`, part of High-Detail Models, no setting of its own. Nine towers, measured from the levels: Xardas' and the farm's with their stair towers (Khorinis), Xardas' old one with its stair tower (Valley of Mines), three in Jharkendar. The corners are drawn in to the circle that touches the middle of every side, so what is near the middle of a side (doors, windows, lamps) stays where it is; grass and forest floor go along with the ground at the foot. Room walls stay, except where they would stick out. The walls one walks against stay eight-sided (up to about 75 cm of air at the biggest corners).
- Not rounded: the ruined eight-sided fortress in the Valley of Mines and Khorinis' city wall towers (built differently).
- 2026-12-28, ground missing beside round towers (user's snapshot at Xardas' tower): the landscape's index buffer numbered the towers' own vertices as in a copy that was never sent to the card. That copy's vertices now follow the two others' in the level's buffer (`LandNewLevel`, `own`, `away`). Test: `test_ground_is_drawn_rounded` with a tower and a window.
- First person (user: "the player character runs ahead of the camera"): the game's own camera trails a running hero by 40-50 cm and the game hides them then. The picture's camera now stands at the hero's place (`CameraHoldAt`), its height still smoothed, and the hero is left out of the picture while the camera's mode is CAMMODFIRSTPERSON (`ModelFrameHide`); shadow and mirror image stay.
- Firs: the original has a layer of dry branches under the crown. Ours were bare whips up to 2 m long; now broken stubs of 10-40 cm.
- Review of the webs (2026-12-28): derivatives are taken of places relative to the eye (fixed); the web model itself, all of it see-through, comes in at once when the pack is read, as glass does (left: seen once per level at most). Cost if wrong: a web that jumps when High-Detail Models is switched.
- 2026-12-28, rooms in round towers (user: "the wall of the tower bent inward through a painting"): rooms are no longer changed at all (`RoomMove` is gone; it also moved walls between two towers by up to a metre). `KeepForRooms` measures what each corner needs, per 40 cm of height, and the outside is rounded there with a smaller circle that touches both sides. Surfaces that go more than 30 cm through the old wall, or through its ledges where those stand out farther (up to 60), ask for nothing: bays, the way into the next tower. Left as it is (review): the outside's normals do not lean where a corner is kept only part of the way up. Cost if wrong: a room's corner that shows outside, or a corner less round than it could be.
- 2026-12-29, furniture (user: more detail for fireplaces, cupboards, the stove, the alchemy table and the rune table): built by `tools/hd/furniture.py` from hearth, cupboard and metalwork; an armchair's armrest had two triangles with a wrong picture (`mended`). No setting of its own: part of High-Detail Models.
- Doors: each is parts of its own in the pack (a trailer of hinges: x, z, degrees, first part, how many), drawn by itself with a turned matrix; up to four a thing, 8 bits each in `VobInstance::doors`/`ModelInstance::doors`. In the ray scene a thing with an open door is its coarse detailed version, so light gets in.
- The door taken is the one nearest the middle of the picture within 2 m of the player, only when the game has nothing in focus. The stove is in focus itself: the key goes to the game first, and only if no cooking started within half a second its door moves; while they cook, the next press moves it at once. Its part hangs on a node turned half round (`DoorsPartAt`). Cost if wrong: a door that opens while the game says "I need a pan".
- Open doors are known by place, not saved, and closed again in a new level. Characters still bump into the closed shape.
- Review of the furniture (2026-12-29), fixed: a window nearer to the middle of the picture gets the key before a door (`WindowsAim`); doors take the key only for models g2render has loaded with hinges (`ControlBlock::doorModels`); doors no longer jump shut when the setting goes off; something in use without a shape is left alone. Minor (deferred): a see-through cupboard's open door is blended twice while its distance version changes; a stove's door has no motion in its first frame; a thing with doors that is moved by the game forgets them.
- 2026-12-29, the staircase in Xardas' tower (user: "make the inner circular walls of the tower where you run up the inside staircase ... round"): `Well` in `g2render/towers.cpp`, two of them (Khorinis; his old tower in the Valley of Mines has the same measures, but one turn of it and some door frames have no light pictures there). The wall (sides 3.95 m from the axis) becomes a circle of 4.00 m, so the torches on it still touch it and none sinks in; the core 1.16 -> 1.18 m. Only what is within 60 cm of the walls moves, heights stay. This changes "rooms are no longer changed at all" for these two rings only. What one walks against stays eight-sided: at the old corners the wall is up to 27 cm nearer than it, about what the body's own width keeps free. Rounded together with the towers (High-Detail Models). Not rounded: the eight-sided main rooms, and the insides of the farm's and Jharkendar's towers, which have no such ring.
- 2026-12-29, clear liquids (user: "make the alchemy table liquids transparent"): opacity .8 -> .3 a layer. On a level top bubbles come up and burst in place (rising ones were drawn out to lines there), and bubbles smaller than a pixel fade instead of growing into foam.
- Review of the staircase (2026-12-29), fixed: in the Valley of Mines the pieces without light pictures stayed eight-sided and the wall gaped beside them. `Work::InWell` now finds them by where they are: everything on the wall or the core, and below the top floor also door frames (to 50 cm out) and what is above a door (to 135 cm, facing down). Above it the roof and the outside meet the wall, so there only what lies on it. Patches of the wall set back up to 12 cm go with it. Measured on both levels' data as edges left open: no new ones in the staircase, a few behind the roof. Minor (deferred): what is above a passage's door bends by up to 10 cm where the wall's circle ends; the stairs' underside is 7 cm short of the core at one corner in the original too; at the foot of one outer pillar in the Valley of Mines the round tower (2026-12-28) leaves a thin gap to the floor.
- Shackles (2026-12-29): the chains that hang from ceilings (`NW_MISC_CHAIN_01`, `OC_LOB_CHAIN`) were rings painted on crossed boards; `tools/hd/shackle.py` forges every link, a cuff with hinge and bolt, and the plate at the ceiling. The bars are twice as thick as the painted ones, as the user asked. Their picture `HD_IRON` is our own and counts as polished metal (world.cpp: PolishedMetal), so it mirrors the room from Very High on; below that it has the small shine of its material. Cost if wrong: chains too heavy for their place.
- Cobwebs (2026-12-29): threads 1.9 times as wide and 1.45 times as dense to the eye (web.py: THICK, HEAVY), as the user asked. Cost if wrong: far webs look like a veil; the check allows no more than 14 % covered.
- Review of the shackles (2026-12-29): the ring at the cuff goes round its band with room for the first link, plate and bolts face outwards, every version draws the same chance numbers (fixed). `test_view_under_water` compared single pixels of light that moves on the bed (12 to 84 from one second to the next); it compares means now.
- Diagonal running, jiggle when going back to straight ahead (2026-12-29, user): while the camera is held, any vertical mouse step let the game camera's whole motion through for 0.6 s, and on the way back that motion is a swing (3 steps: 8.5 deg, 1 m, in a recorded session). Now a step lets through at most 0.15 deg of the game's own tilt, only in the mouse's direction (measured: 0.06 to 0.13 deg a step), and the camera circles the hero for it instead of copying the game's distance and height. What the game does not use within 0.15 s is forgotten, so a long look does not save up enough for a swing (review). With our own wall test the game camera coming closer no longer counts as a wall: it also does that when the hero bumps into something and slows down, and the view jumped in by a metre. Cost if wrong: with a much higher mouse sensitivity, or the game's inverted look-around, looking up or down during a diagonal run answers too little.

## 2026-12-30: the jiggle after diagonal running, second part

- The user: "jiggle happens every time". The recordings show it: 0.25 to 0.35 s after the strafe key is released, one single frame is turned
  by 0.5 to 1 degree (up to 6 cm sideways) and the next is back. 198 of 305 recorded releases had it. The frame lies between "the hero is
  still turned" (mode 1) and "wait for the game's camera" (mode 2); in it the yaw correction was already fading out, by 6 % at 40 fps, of
  a game camera still 8 to 15 degrees off. Now held in mode 1 too. The rest (9 releases) is the user's own turning with the mouse.
  The first fix missed it because its check looked at ranges over seconds and took half a degree for nothing.
- Found with it: on slopes at 40 fps the smoothed height moved fast and slow by turns (47 to 218 cm/s), because the elastic filter overshoots
  in steps of 25 ms. It is computed in steps of at most 4 ms now; at high frame rates nothing changes.
- 2026-12-30, the camera bobs while running diagonally (user: "the camera is bobbing up and down too much again"): while the camera is held, and until it is handed back, its height hangs on the hero's average height. That average came from the elastic filter, which stiffens when it falls behind: on a slope it let the whole step bounce through (recorded downhill runs: 1.7 cm at step rhythm, the game's own camera 0.2), and there the handing back hardly ever ended. Now `StepMeanAdd`: the mean over exactly one step (2.5 steps a second at every frame rate), then a soft follower that knows the slope. Recorded runs: 0.1 cm at step rhythm, slow bumps a quarter less - cost: where a steep hill starts all at once the camera is up to 30 cm behind for about two seconds, and after a ledge of a metre it goes 20 cm too low for a moment
- 2026-12-30, the camera goes to and fro while running (user: "the camera seems to pull back a bit then suddenly pull forward over and over when running forward"): that is the game's own. The hero runs in surges of 14 cm and the game's camera follows late, so the distance swings by 17 cm every stride. `SteadyDistance` keeps it at its mean over a stride (0.8 s, one leg pushes harder), at most 12 cm off the game's; a sudden pull-in or a cut is the game's at once, and further out only where the wall test is clear. Off with [Camera] SmoothVertical=0 or [Movement] Diagonal=0 - cost: the camera now surges forward with the hero, and a change of distance comes up to 12 cm late
- 2026-12-30, the hero runs in surges (user: "can you fix the hero's run so he doesn't surge, making each leg push the same?"): one leg slows him to 253 cm/s, the other throws him on at 440, 14 cm to and fro. `src/even_run.cpp` puts the way of the loaded run loops (`S_...RUNL`, one per weapon) on a straight line, at the same speed, and bends both legs anew so that the feet stand where they stood. Only in memory; the game's files stay. Done when an animation is about to follow the one playing, so nothing jumps. The people of the game share these loops, so they run evenly too, from the moment the hero has used that loop. Walking and sneaking stay as they are, and so do animals (their front legs would slide). No setting. Cost if wrong: the run looks smoother than one may like.
- 2026-12-31, the picture flickers between the game's and g2render's after loading (user: "the screen flickers between original and rtx rendering a few times before it stays on the new renderer"): g2render needed 9 s after loading and the game drew meanwhile; then single frames missed the 60 ms deadline, and a late picture between two frames cost the next whole frame. Now the first frame of a level waits up to 60 s, an ordinary one 1 s, also for a late picture between; the first pictures (textures and far trees still missing) are drawn but not shown until 6 frames bring nothing new, at most 2.5 s; g2render sets up the card, DLSS and FSR while the game is in its menu. The log names every change of who draws. Measured: one change after loading, none after. Not waited for: a new g2render after a crash, where the game goes on. Cost if wrong: a card that always needs more than 60 ms shows few frames a second instead of falling back to the game's picture.
- 2027-01-01, bare, old and dead trees of the Valley of Mines (user: "different types of trees, some with no leaves. All of these need to be modernized"): eight models, `tools/hd/bare.py`. They had only been rounded (`plants.curved`) or traced flat (`roots.grown`), so their branches were still painted cards. Now the trunk has bark ridges, and boughs grow to the places the painted branches reach, moved off the card, with side twigs. Dead fans are domes of bare sprays (`HD_DRY_TWIGS`), broken ends have splinters. At most 66,000 triangles close by, 3,000 far away. `bare.faults` refuses a tree that is thinner than the game's (92 % close by, 60 % far away), inside out or out of place; it found both the trunk's normals pointing inward and the old hollow tree being too thin. Cost if wrong: the far versions are thinner than the painted ones.
