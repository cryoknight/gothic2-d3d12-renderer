# Group 14: the stiff parts of jointed models

Chests, doors, beds, chairs, thrones, stoves, smithies, golems, skeletons, crawlers: models that move on joints, whose parts are stiff.

- `tools/hd/parts.py` takes 416 parts out of the game's .MDM and .MDL files. The same builders as for still things round them and wear
  their edges (`part_best` in pack.py takes the first one that passes the checks); 415 pass, one part of a golem stays as it is.
- The game sends these parts without a name. Both sides call a part `PART_` and a checksum of its corners' places and uvs
  (`HdPartName`, hd_pack.cpp). In the game all 415 were found and loaded.
- A part that no builder improves is left alone; the self-test fails if that happens to more than a third.

Looked at in the game, with and without: chests, stools, beds, a door, the smithy at Onar's farm. Lids, stools and bed ends are round now;
doors change little. Not seen: golems, crawlers, thrones and stoves up close; skeletons (they had moved away).
Graphics card there 10.4 to 11.4 ms on average with everything on; the parts' own share was not measured apart.
