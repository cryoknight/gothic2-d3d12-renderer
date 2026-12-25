# Heavier ray tracing levels

Approved by the user on 2026-12-24 ("sure, add more raytracing levels after the models"); no RTX Remix.

Today every level traces the light of sun, moon and lamps for each pixel, but takes bounced light from three grids of probes. That is soft:
nothing darkens where things touch, and colour bleeds only over metres. Two new values of `[RayTracing] Quality`, after High:

| | Very High | Ultra |
|---|---|---|
| lamps asked per pixel | 4 | 6 |
| bounced light | one ray a pixel; where it lands: sun, a lamp, the probes | two rays a pixel, each bounces twice before the probes answer |
| polished metal | traced reflections | traced reflections, more rays |

- The probes stay: they give the light at a ray's end (so all further bounces are in it), and the light of what is drawn after the picture is lit.
- The overall brightness must stay that of High: the levels differ in detail, not in mood.
- Low, Medium and High do not change. Default stays Medium.
- Goal on the RTX 4060 Ti: Very High within 5 ms more than High, Ultra as heavy as it needs to be, and its note in F10 says so.
- Considered: separate pictures for direct and bounced light, each smoothed by itself. Better in theory, twice the smoothing cost; only if shadows get soft.
