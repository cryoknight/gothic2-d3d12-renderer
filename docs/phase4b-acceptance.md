# Phase 4B acceptance (High-Detail Models: the firs)

Exe: community 2.6 fix + LAA. GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium unless noted.
Method: unattended sessions (`tools/autotest.py`), pictures of the same spots with the switch off and on.

## The pack (`tools\hd\build.bat`)
8 fir models, 2 textures, 32 MB, made in 18 s; a second run finds it up to date in 0.4 s.
Triangles per tree in the four distance versions (to 12 m, 35 m, 90 m, beyond): about 30,000 / 7,900 / 3,100 / 580 for the
largest single fir (original: 99); groves of nine: 59,700 / 25,800 / 5,700 / 3,100.
`python tools/hd/pack.py --selftest`: height, width, underside, triangle limits, file format.

## In the levels
| Level | Firs built into the level | Firs as objects |
|---|---|---|
| Khorinis | 356 found exactly, 241 replaced by one of the same height and reach (search: 1.3 s in the background) | by model name |
| Jharkendar | none (no needle trees) | none |
| Valley of Mines | none | 190, of two models that are in the pack - NOT looked at in the game: no savegame starts there |

## Cost (same forest spot, 600-frame averages)
| | off | on | limit |
|---|---|---|---|
| Graphics card per frame | 9.2 - 9.5 ms | 8.6 ms | +2 ms |
| Video memory | 938 MB | 979 MB | +4 GB |

## Looked at
Six forest spots at noon, one also at night, in Enhanced and with F10 open; waterfall pool; one fir group from 9 m to 98 m.

## Found in the pictures and fixed
| Finding | Fix | Check |
|---|---|---|
| Crowns too thin far away | the game's alpha limit is 176, not 128: mip levels keep the covered area at 176 | pack self-test |
| Twigs hung up to 4 m below the original's crown, in people's faces | tips bend up to a height of their own | "twigs hang" in the self-test |
| Then: underside cut off in a straight line | uneven underside per direction | "flat underside" in the self-test |
| One stray branch made a replaced fir far too wide (4.5 times in the test) | reach = what 90 % of the crown stays within | test_unmatched_ignores_a_stray_branch |
| Greener and cooler than its neighbours | twig colour matched | by eye |

## Not checked
Valley of Mines in the game; fir sway next to the player for a long time; a card with little video memory.
