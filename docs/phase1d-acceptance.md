# Phase 1D acceptance (characters and animals drawn by g2render, `[Models] Source=engine`)

Exe: community 2.6 fix + LAA. GPU: RTX 4060 Ti. 1920x1080 borderless.
Method: Keypad minus snapshot pairs (`-engine.bmp` = g2render composited frame, `-stream.bmp` = the next frame drawn
entirely by the game, `-light.csv` with one `#model` row per model; those rows always say "game" because the
reference frame is forced to the stream). Because of that, takeover is measured by the "model draws left to
g2render N, kept by the game M" figure on the log's "world: N frames" line. Session logs: `docs/logs/phase1d-*.log`.

## What g2render draws now
Skinned body and armour meshes (bones from the engine each frame, skinned on the GPU) and items attached to
bones, with the same vertex-light formula as static objects; per-NPC body/skin variants through texture swaps
(zCModelTexAniState, up to 8 per model, IPC v5). Left to the game: faces/heads (morph meshes), hair and other
see-through parts, inventory and chest previews (1E).

## User checks
| Check | Result |
|---|---|
| Town NPCs up close, hero, dialogue close-up | fine |
| Flicker on bare skin / armour (double draw with body variant texture) | found, fixed (texture swaps); fine |
| Combat: melee, bow, spell | fine |
| Swimming, armour change, animals/monsters | fine |
| Level change and back, savegame load | landscape/walls missing found, fixed (material blend func is one byte); fine |

Model draws left to g2render about 75% (rest mostly faces). No hangs or crashes in the sessions.
