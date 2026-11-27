# D272. The portrait: the Eye model tab renders the kind of eye

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

**The portrait: the Eye model tab renders the kind of eye** ([8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population); the PI: *"render two eyes view from the front with a light also on the front maybe below the camera. Eye looking at infinity"*): `render_eye_portrait` (the renderer's ray tracer, the population's globe by `EyeSurfaces::from_population`), both eyes, a camera on the midline and a light below it, the lines of sight parallel; drawn again on a thread when a number changes, the old picture staying until the new one is ready; `openiris2-render --portrait FILE [--population NAME]`. Tests: the pupils dark and mirrored about the middle, the same eye at twice the size the same picture, a wider pupil range bigger pupils. Not shown: vertical kappa, a slit pupil.

From UI-SPEC 10 (the row of 2026-11-24, the Eye model tab): the picture is under the drawing, both eyes of the kind from the front (the subject's left on the right), looking at infinity, a light just below the camera, drawn by the renderer from the tab's numbers and again in the background when a number changes. It is as wide as the column lets it but no taller than a third of the tab, the drawing above it taking the rest. In the same change the drawing's labels were kept inside it (a small eye's *C1* label ran off its left edge) and *visual axis* sits higher, clear of *apex*.
