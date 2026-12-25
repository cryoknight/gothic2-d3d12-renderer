# Group 14: the stiff parts of jointed models

Chests, doors, beds, chairs, thrones, stoves, smithies, golems, skeletons, crawlers: models that move on joints, whose parts are stiff.

- `tools/hd/parts.py` takes 416 parts out of the game's .MDM and .MDL files. The same builders as for still things round them and wear
  their edges (`part_best` in pack.py takes the first one that passes the checks); 415 pass, one part of a golem stays as it is.
- The game sends these parts without a name. Both sides call a part `PART_` and a checksum of its corners' places and uvs
  (`HdPartName`, hd_pack.cpp). In the game all 415 were loaded and none was refused;
  which of them the game really showed is not logged.
- A part that no builder improves is left alone; the self-test fails if that happens to more than one in twenty, and plants seven
  damages in three parts.

Looked at in the game, with and without: chests, stools, beds, a door, the smithy at Onar's farm. Lids, stools and bed ends are round now;
doors change little. Not seen: golems, crawlers, thrones and stoves up close; skeletons (they had moved away).
Graphics card there 10.4 to 11.4 ms on average with everything on; the parts' own share was not measured apart.

Review (nothing critical, three important): with ray tracing a part that lies more than a few cm inside the game's shape got no light
(measured 0.000 instead of 1.471, now 1.483); versions changed at once at 15 m and stayed there however far away, now they dissolve as
those of still things do and get simpler with distance; the self-test had no damaged parts. Also: a builder that fails no longer keeps
the others from trying; a file that cannot be read is named. Left: two parts with the same corners and other pictures share one relief.
