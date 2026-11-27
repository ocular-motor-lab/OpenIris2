# D206. The readers through the eye in 3D

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

**The readers through the eye in 3D** ([8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), step 4): `GlobeOf::eye_now` gives every eye step the eye in 3D in its camera this frame, the eye model's or before a calibration the default eye's (`GlobeSetup::eye`; `ModelEye` and `GlobeSetup` lose their separate shape). Torsion samples the iris through the lens; the eyelids project the lids through it and read models on the vector too, and corners placed by hand become directions through it (`eye_sphere_point`, `eye_ray_distance`), drawn back where placed; DPI's predicted P1 is the light's reflection (`eye_glint`), and `glints_of_lights` goes. With corners found, the lids' elevation is 5 to 6° low on the rendered eyes (the lid sphere at its bound, as before).

From PLUGINS-SPEC 8.5.3: step 4, the readers (2026-11-20), the numbers it was tested with: corners placed by hand are turned into directions through the lens, so they are drawn back exactly where placed (1e-11 px, from 10 px seen orthographically); DPI's predicted P1 is the nearest light's reflection on the cornea (`eye_glint`) of the eye whose pupil shows at the rough center, within 0.3 mm of the rendered truth on the true eye and half the misplacement on the rig's (`glints_of_lights` goes). The default eye before a calibration is a typical eye where the rig says eyes usually are, its kappa nasal; in another camera of the same eye, the eye is seen from that camera where it is now.
