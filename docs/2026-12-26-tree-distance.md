# Trees and land seen from far away

Asked for on 2026-12-26: large trees stay solid farther out, as a slider up to 500 m, and a scroll bar for the F10 menu.

## What the game does
Trees that are objects of their own fade out at about 75 m, and beyond that they are not drawn. In open country the haze is complete
at about 85 m (less in misty places: 35 to 60 m) and the game's far plane lies just behind it, at about 90 m.
So trees drawn farther away alone changed nothing: they stood inside the haze. That showed only in views chosen for it
(build/4e/vista.py finds the places with the most far trees in clear sight).

## What `[Vegetation] Distance` does (75 to 500 m, default 300; off in Vanilla)
- **Trees** (`src/ray_vobs.cpp`): the ones the game leaves out are added, lit as the game lights its objects: ambient 0.3 x static light x
  day colour, plus the directional light 0.885 x (static light / 255)^2 x day colour. An object the game never drew has no static light yet
  (0): it gets A5A5A5 from (0.67, -0.33, -0.67), what the game works out for nearly every tree in the open (measured: 9C to CC). The game's own fading trees are made solid.
  Over the last 15 % of the distance a tree dissolves pixel by pixel instead of turning see-through.
- **Haze and far plane** (`WorldFrameSeeFar`): the haze's end moves back by distance / H, its start by the square root of that; H is the farthest
  end of the game's haze in this level so far (85 m here; it depends on the game's sight setting), so what is
  near keeps its haze; a misty place stays mistier than others. The far plane moves by the same share, at most to 1 km. Not under water.
- **Depth**: the game still has its own far plane. The picture's depth is converted when it is laid into the game's scene
  (both are a + b / z, so the conversion is linear); what lies beyond the game's far plane is just in front of its end.
- What the game still draws into the picture itself gets the same haze (`WorldFrameGameFog`).
- If water, objects, models, vegetation or effects are left to the game (`Source=stream`), nothing of this happens: those end where its view ends.
- At 75 m everything is as before.

## Objects (asked for later the same day)
Every mesh object, and the rigid parts of jointed ones (chests, doors, levers), is seen for 200 times its radius, at most to the slider's
distance: then it is some 9 pixels tall, and it dissolves over the last 15 %. What the game leaves out nearer than 50 m stays out: it has a
reason for that (a room it takes for unseen); such things dissolve from 60 to 50 m. An object with a shorter distance of its own
(zCVob +0xD0; none in Khorinis) is taken over where that ends. Nothing is shown before its textures are there. Without room for all, those that look largest are shown; there is room for 8192 instances now (it was 4096: over the roofs
of Khorinis some 2240 far ones are in view, and 1024 places are kept for near things).
Checked: 51 jointed objects had the same pose far away as when the game drew them.
Cost over the roofs of Khorinis at 300 m, off and on: graphics card 12.15 / 12.39 and 10.80 / 11.43 ms, recording 1.8 / 3.1 ms.
On the game's side 1.2 ms a frame there, 0.9 ms with few objects in view (this includes looking through the level's 23000 objects, a part each frame, as before).

## Menu
18 rows a page. The bar at the right can be dragged, a click beside its thumb brings it there, and Page Up / Page Down and the wheel work too
(over a value the wheel still changes that value).

## Cost (RTX 4060 Ti, RTX mode, very high rays, DLSS Quality; hill at 48544,6533,234, midday)
Graphics card 10.3 ms at 75 m, 11.4 at 300 m, 11.9 at 500 m. Recording 1.4 / 1.6 / 1.85 ms.

## Seen
Khorinis: two open views at 75, 150, 300 and 500 m, night, dawn, midday, Enhanced mode, a forest path. Valley of Mines: before the haze moved.
Not seen: walking, Jharkendar and Irdorath, the new haze in the Valley of Mines, heavy rain.

## Known limits
- Creatures and people: see "Creatures and people" below.
- Flags and other objects that change their shape, particles (smoke, fire) and decals still end where the game ends them.
- Only trees throw shadows from beyond 100 m when they are out of view.
- Far objects under a roof that the game never drew get the light of the open air until it draws them.
- From places no player reaches, holes and stretched pictures at the back of the land can be seen.
- A frame that g2render misses is drawn by the game, with its near haze: a flash. In test sessions this happens once or twice, while a level loads.
- The shadow of a dissolving tree goes at once, at about 92 % of the distance, where haze hides most of it.
- Long rooms and caves are seen farther along, too.

## Found on the way: firs of the level
Two firs that touch are joined in the level's data so that lower branches of one count as the other's. The first got a stand-in too wide, the
second a pine (only its top was left). Branches that stand nearer to a neighbour's trunk now go to that one, and where the leaves begin counts
when a stand-in is chosen (`g2render/tree_match.cpp`).

## Creatures and people ([Creatures] Distance, 45 to 100 m; 45 = the game's own, the default)
The game's spawn manager puts them into the world at 45 m and takes them out at 50 m (floats at 0x8BACD0 and 0x8BACD4; `src/creature_range.cpp`
changes both and keeps the gap). This changes the game: farther ones also move, hunt and fight there.
The game draws small things only as far as some 30 to 37 m (0x6013E0: half its view, less for what is small), so raising the range alone shows
nothing. Those it leaves out are read from its models each frame (`RayVobCreatures`, `ModelReadFar`) and drawn by g2render, whatever the range:
at 45 m, too, they no longer vanish at 37 m. They dissolve over the last 15 %. Never farther than the tree distance; with `[Vegetation]
Distance=75` not beyond 75 m. Nearer than 10 m only what the game draws is drawn.
No fur or hair while they dissolve; no shadow beyond 50 % gone. Their ray-traced shadows reach as far as they do.
Their light (Enhanced; RTX has its own): the game keeps none for those it has not drawn, and an old one for those it has. Taken from the ground
beneath them: halfway between its light and white, as measured on seven that the game drew. In rooms (a lightmap) without the sun; not measured there.
Limits: see-through parts and particles (torch flames) come only when the game draws them; the shadow of one farther than 30 m goes when it leaves
the view; it is never raised beyond the tree distance, and with [Water], [Vobs], [Vegetation], [Models] or [Effects] Source=stream not at all: nobody would be drawn there.

Seen: Lobart's farm (22 of 23 in view up to 98 m drawn, they work and graze), over Khorinis (63 behind walls).
Cost over Khorinis, frame generation off: 28.5 ms a frame at 45 m (16 far ones, 0.5 ms of it to read them), 30.4 at 100 m (67, 1.8 ms).
Not checked: a long game with it, fights far away, quests that depend on who meets whom.
