# Phase 4E group 5: barrels and crates

`tools/hd/wood.py`: 10 models - the harbour's barrel, both stacks of barrels, the Old Camp's three (same shape, another picture), the
crate and the pile of crates, each also under its second name. The game's own pictures; the shapes follow what is painted there.

- Barrel: round instead of eight-sided, 16 staves with joints, 4 raised hoops, a rim, the lid 9 mm lower with two battens.
  3272 / 1096 / 392 / 64 triangles (the game: 60), to 7, 18 and 45 m times its size.
- Crate: boards 9 mm lower, the painted battens lie on them as real boards. 412 / 412 / 252 / 12 triangles (the game: 12).
- Stacks: every barrel and box is found and made by itself; a barrel's place comes from its picture (worst point 1 mm off).
- Nothing lies more than 9 mm under the game's surface: light rays start 1 cm out and still meet the game's simple shape.
- Ruling: corners broken off the pile's crates are whole now - cost if wrong: a few cm of a corner.
- Ruling: the broken crate, the broken barrels, the lying barrel with its stand (OC_BARREL_V2) and the barrel of weapons keep the 4D
  shapes: one of each kind in few places - cost if wrong: they look simpler next to the new ones.

## Self-test
Size, triangles, facing, open rims, depth (1 cm), and in front of three points of each of the game's triangles the same place of the
picture. Noticed on a barrel and a crate: turned triangles, too large, half a cm too small, a shifted or mirrored picture, missing triangles
(a crate's: in 2 of 4 versions). Not noticed: a barrel turned by 5 degrees, a crate's battens beside the painted ones.

## In the game
Off and on at five places in the harbour: no gaps, flicker or wrong shadows in the pictures. Not looked at: the Old Camp, the farthest
versions, how one version takes over from the next while walking.

## Review
No critical findings. Fixed, each seen first: a crate that a mod has made crooked lost a side or stopped the whole build (such a model keeps
the game's shape now); a changed harbour barrel was replaced by the standard one; one could look through the ends of the battens from below;
ends of battens in one plane (could flicker); joints of the staves up to 1.5 cm deep and every second one 1 cm beside the painted line; the
farthest barrel had flat sides; one unreadable model stopped the pack's build.
- Ruling: undersides of crossing battens lie in one plane - they lie on the boards, nobody sees them.
