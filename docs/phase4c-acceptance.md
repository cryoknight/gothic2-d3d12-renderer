# Phase 4C acceptance (High-Detail Models: enlarged textures with relief)

Exe: community 2.6 fix + LAA. GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium unless noted.
Method: unattended sessions (`tools/autotest.py`), pictures of the same spots with the switch off and on.

## The pack
2,119 textures (up to 256 pixels four times, 512 and 1024 twice), 1,842 with relief (those with holes have none), 3.0 GB.
About 1.5 s per texture. `python tools/hd/enlarge.py --selftest`: colours kept, edges tile, holes keep their share, a
dome points outwards, stop and continue, a damaged file is made again, one missing picture does not stop the rest.

## Cost (600-frame averages, nothing else running)
| | off | on | limit |
|---|---|---|---|
| Town, graphics card per frame | 9.7 - 10.0 ms | 10.7 ms | +2 ms |
| Forest, graphics card per frame | 10.4 - 10.9 ms | 11.9 ms | +2 ms |
| Video memory | 993 MB | 1,540 - 1,560 MB | +4 GB |

## Looked at
Rocks and forest at noon, town by day and night, monastery, waterfall pool, temple in Jharkendar; town also in Enhanced.

## Found and fixed
| Finding | Fix | Check |
|---|---|---|
| Lawns turned into a flat carpet | the scattered grass keeps the game's textures | by eye |
| Relief hardly visible | 1.8 times as strong, by eye | by eye; the relief tests |
| Bumps indoors were lit by the sun outside (review) | what the lamps can explain is theirs | test_relief_indoors_follows_the_lamp |
| With little video memory far walls won over near things (review) | the nearest get the room | test_big_texture_near_one_first |
| Memory was not given back when off (review) | after 5 s | test_big_texture_given_back_when_off |

## Not checked
Faces in a conversation, shimmer in motion, long play, a card with little video memory (only the tests), Valley of Mines.
