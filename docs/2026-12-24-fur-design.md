# Fur

Part of "a detailed version of every model" (docs/2026-12-23-modes-and-high-detail-design.md, group 4E). The user asked for a sample
of creatures and armour first: build/hd/fur-sample.png.

**What.** Animals, trolls, orcs and fur-trimmed armour get real fur: narrow blades that stand on the game's own body, lie the way the
painted hair does and have the picture's colour at their root. The body itself stays the game's (already rounded, with the sharper
picture). Vanilla and "High-Detail Models" off: none.

**Approaches.**
1. *Blades on top of the body, moved by the same bones* - chosen. Works with every pose, colour variant and camera.
2. Shells (layers of the body, each with holes): cheap from afar, but the outline looks cut and the layers show from the side.
3. New bodies with fur modelled in: would have to replace what the game animates, and gains nothing over 1.

**How.**
- `tools/hd/fur.py` grows the blades on the rounded body at rest and writes, per blade: place, normal, direction, up to four bones with
  their shares, uv at its root and along it, length, width (48 bytes). The bones' places at rest are not in the game's files; they follow from the weights, which
  hold each point in its bones' space. Blades that need a bone whose place does not follow are left out.
- The body's record from ddraw.dll has no name. The pack's file is called after a checksum of its uvs and bones: `FUR_<crc>`.
- `VSFur` (models.hlsl) moves a blade with this frame's bones and the last one's (motion for DLSS), fatness and scale included.
- Distance: the blades lie in random order, each with a rank. Up to 4.5 m all are drawn, then fewer and wider ones; each shrinks before it
  goes, so nothing pops. From 12 to 25 m the rest gets shorter until none is left.
- The rays meet the body alone. Blades start their rays 2.5 cm out; in the deepest hollows of a troll that may not be enough.
- Its colour is the game's own picture of that body, the variant this creature wears included.

**Limits.** At most 40,000 blades a model. Within the 2 ms and 4 GB of all high detail together.
