# D272. The portrait: the Eye model tab renders the kind of eye

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

**The portrait: the Eye model tab renders the kind of eye** ([8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population); the PI: *"render two eyes view from the front with a light also on the front maybe below the camera. Eye looking at infinity"*): `render_eye_portrait` (the renderer's ray tracer, the population's globe by `EyeSurfaces::from_population`), both eyes, a camera on the midline and a light below it, the lines of sight parallel; drawn again on a thread when a number changes, the old picture staying until the new one is ready; `openiris2-render --portrait FILE [--population NAME]`. Tests: the pupils dark and mirrored about the middle, the same eye at twice the size the same picture, a wider pupil range bigger pupils. Not shown: vertical kappa, a slit pupil.
