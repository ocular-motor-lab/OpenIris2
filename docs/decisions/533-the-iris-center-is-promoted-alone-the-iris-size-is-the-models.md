# D533. The iris center is promoted alone; the iris's size is a property of the model

- **Date:** 2026-11-29
- **Who:** the PI (#53, reviewing the proposed outputs for the freeze)
- **Spec:** [outputs README](../outputs/README.md), [interfaces](../interfaces.md), [SPEC 10.4](../spec/SPEC.md)
- **Follows:** [D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md), [D530](530-the-head-outputs-follow-the-eyes-quaternion-and-angles-apart.md)

**The decision.** Of the 17 proposed outputs, `oi/iris/center` becomes `stable`. Nothing else changes status: the other 16 stay `proposed` and count as changing.

- **`oi/iris/center` is stable:** the center of the iris in image pixels, x right, y down. Its definition is promised from now on.
- **`oi/iris/size` and `oi/iris/ellipse` stay proposed.** The iris's size is a property of the eye model (the eye's radius and the iris's fraction of it), not something each frame measures, so promising a per-frame size output now would promise the wrong thing. If automatic iris detection is added, it will probably come with a contour of harmonics like the pupil's ([#99](https://github.com/ocular-motor-lab/OpenIris2/issues/99)), and the iris's shape outputs are decided with it.
- **The rest stays changing, as proposed in the review:** the pupil's contour and ellipse (wait for #99), the approximate pupil, the torsion angle, the eyelids' three outputs, and the images and frames that follow the `.oivid` format.

**Why:** a promised definition cannot change. The center is settled; the size and the shape are not.
