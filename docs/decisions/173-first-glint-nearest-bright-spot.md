# D173. The first glint is the nearest of the spots with at least a quarter of the brightest's light

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

**Which glint is the cornea's** (the PI: P1 is much brighter; P4 shows much only with DPI's setups). `glints.blob` keeps every spot, nearest the pupil first, but its first glint is the nearest of the spots with at least a quarter of the brightest's light (the light summed over the spot); the others follow, nearest first, all kept (the eyelid step masks every glint).

What it answered (part 2a of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), 2026-11-17): on the desk the rendered P4 (the lens's back, inside the pupil) passed the glints' threshold when the eye turned, and the glints step listed the spot nearest the pupil first, so the first glint was not the cornea's and the eye's center in the image jumped about 120 px, as the pupil-to-glint gaze would have.

Tried and set aside: dropping the dim spots (the goggles' other light's own reflection has 5 to 25 % of the main one's light, the desk's P4 more than 10 %, and the eyelid step lost the masks), and the brightest first (looking down, a bigger bright spot on the lid or the sclera outshines P1, and the right eye's grid fitted k = 0.54).

Telling the glints apart stays open: after a head move on the goggles with the pupil-to-glint vector, 5 % of frames were 20° off from a wrong first glint (the roadmap's *Which glint is which*). Related: [D172](172-track-slip-first-then-follow-head.md); the glint detector was later merged with P1's ([D290](290-one-glint-detector-p1-is-the.md)).
