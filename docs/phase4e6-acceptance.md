# Phase 4E group 6: the market stall's food

`tools/hd/stall.py`: fish, potatoes, onions, bread, fruit, four baskets and a bowl of grain, which the game only paints on a flat board
(NW_CITY_MARKETSTALL_FOOD_01). The game's stall stays as it is; the food lies on it as bodies, in the same places, in the same picture.
Places were measured in the picture by hand (texels of 512 x 512).

- 16188 / 6182 / 2430 / 108 triangles, to 7, 18 and 45 m; the last is the game's own.
- Light rays meet the game's flat board: the food throws no shadows of its own on other things, and takes the light of its place.
- Ruling: the stall with furs, shield and rope (NW_CITY_MARKETSTALL_JUNKSHOP_01) stays flat: it is in none of the places looked at so far -
  cost if wrong: one stall looks plainer than its neighbour.
- Ruling: no worn edges for cupboards, tables, carts and fences: tried, the difference can hardly be seen next to the relief of the
  textures - cost if wrong: their edges stay sharp.

## Self-test
The game's stall unchanged; the food not under the board, at most 18 cm high, at most 6 cm beside its picture, normals, triangles.
Noticed in all three versions: food sunk by 3 cm, moved by 8 cm, wrong picture, turned triangles, 30 % higher.

## In the game
Off and on at two stalls (upper town gate, harbour), from 2 to 5 m: no gaps or flicker in the pictures. Not looked at: the other stalls,
the simpler versions, evening light.
