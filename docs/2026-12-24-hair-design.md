# Real hair and beards

Intent: people's hair is painted on angular heads. Strands grow where it is painted, in its colour, along its painted lines.

- **Strands per head shape** (`HAIR_<head>.g2hd`, 23 heads, at most 24,000 each): three corner numbers of the game's head mesh and the
  spot between them, so that a strand follows a talking face; the way of the picture's u and v there; the longest it may be (nothing hangs over the eyes).
- **A map per face picture** (all in `HAIR_MAPS.g2hd`, 128 x 128, four bytes): length (0: no hair), the painted line's angle, how sure that is, beard.
  Found automatically: a spot is hair if it is nearer to the scalp's look than to the cheeks'. A smooth scalp is shaved; one painted as speckles
  is cropped (1 cm). Short lists name tattooed heads, headscarves and the bonnet.
- Any head goes with any face, as in the game; a picture that was not there when the pack was built has no map and keeps its painted hair.
- `VSHair` puts a strand together from both; the strands get fewer, broader and shorter with distance, as fur does (FurShare, FurLength).
- Approaches not taken: strands for each pair of head and face (3,500 pairs); growing them on the graphics card without a map (needs the
  scalp's look each frame).
- Limits: no shadow of their own in the rays, no wind, none under helmets, hats and hoods: they are part of the armour's body, on the head's bone, and the renderer sees that they reach above the eyes.
- Checks: every face has a map or stands on a list; bald faces have none; no strand over the eyes; made-up damage must be noticed.
