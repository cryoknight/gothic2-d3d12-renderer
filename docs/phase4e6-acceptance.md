# Phase 4E group 6: the four market stalls, the firewood stack, see-through textures

`tools/hd/stall.py`: what the game only paints on the flat boards of its four stalls lies on them as bodies, in the same places and with
the same picture: food, junk (rugs, furs, saddle, shield, arrows, rope), alchemy (bottles, herbs, books, scrolls) and weapons.
`tools/hd/logs.py`: 69 log ends on each side of OC_FIREWOOD_V3 stand out 1 to 6 cm. The game's own models stay as they are underneath.

| Model | Triangles to 7, 18, 90 m and beyond (times the size) |
|---|---|
| NW_CITY_MARKETSTALL_FOOD_01 | 16188 / 6182 / 2430 / 108 |
| NW_CITY_MARKETSTALL_JUNKSHOP_01 | 25609 / 9114 / 3088 / 108 |
| NW_CITY_MARKETSTALL_ALCHEMY_01 | 25292 / 8766 / 2912 / 108 |
| NW_CITY_MARKETSTALL_WEAPONS_01 | 5289 / 2398 / 1157 / 108 |
| OC_FIREWOOD_V3 | 14238 / 5406 / 3336 / 438 |

- Light rays meet the game's flat board: the goods throw no shadows of their own on other things, and take the light of their place.
- Withdrawn: "the junk stall stays flat" and "no worn edges for cupboards, tables, carts and fences". The user wants no model left as it is
  (2026-12-23).

## See-through textures (`enlarge.py`)
With high detail on, a white panel stood beside a tent: NW_MISC_FULLALPHA_01, white and wholly see-through, came out solid. The step that
keeps the solid share the same went wrong where hardly anything is solid. 24 textures were made again: hidden surfaces, cobwebs, dust,
fog, and blood marks and small effects that had a faint veil. The review found the veil in 22 more, and solid parts that the first fix
made too thin. The rule now keeps clear parts clear and solid parts solid, on the smaller levels too, and all 280 textures with an alpha
of their own were made again. Compared with the game's (the 277 with holes): no veil where the game is clear, nothing solid below 240 of
255; solid share more than 1.5 % off in three (MODIFLAG01 4.6, WASHSELF2 3.4, NW_HARBOUR_FISHINGNET_03 2.5 % too much); mean alpha off by
more than 5 in 21, by more than 10 in 4, by more than 20 in none.

## Self-test
Game's model unchanged, number of triangles, how high and how deep, beside its picture, inside the picture, normals, looking down.
Noticed in all three versions of all five models: goods 2 cm too high (logs 12 % further out), moved by 8 cm, turned triangles.
The textures' checks failed on the old rules: something solid from nothing, a veil around a blot.

## Review of the first part (the food), 0 critical, 0 important, 5 minor
- Fixed: basket walls took their light from under the board; a changed picture was not noticed by `--check`; the simplest version ended
  at 45 m, now 90 m; the self-check let missing and floating food pass; two flat stalls were not mentioned.
- Left: a mod that paints the picture differently under the same name still gets the bodies in the old places.

## Review of the rest, 0 critical, 1 important, 4 minor: all fixed
- A mod's stall picture of another size stopped the whole build. It is read at any size now, and a model that a generator cannot use
  stays as the game has it while the rest is made (tried with a generator that fails).
- Transparency: see above. - The self-check compares number, area and centre of what was added: collapsed, missing and floating goods
  are noticed (tried on all five models).

## In the game
- Seen off and on: the three new stalls on the marketplace, 2 to 5 m; firewood at three places. No gaps or flicker in the pictures.
- Seen after the last change (edges of the swords, scrolls): the alchemy and weapon stalls.
- The tent after the fix: no white panel, on and off alike. 12.3 ms a frame there and at the marketplace, 1,788 MB.
- NOT seen: the simpler versions, evening light.
