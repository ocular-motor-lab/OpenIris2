# D207. The eye's corners are typical until moved

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)
- **Was cited as:** PLUGINS-SPEC 24.10 decision 9 (before the log)

**The eye's corners are typical until moved** ([24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners), decision 9): every eye model has its corners (`lids`; `typical_corners`: 55° either side, the inner 2° below, the outer 3° above, on the sphere through the cornea's apex), kept by every fit; *Calibrate by hand* offers them where they show and moves them with the globe. The eyelid step's search for the corners and the sphere goes; `corners_px` goes.

From PLUGINS-SPEC 24.10, the PI, 2026-11-20: *"Automatic placement of the corners was terrible the last time I tried. I think they should just go to a fixed place in the sphere for everyone. Then they can be adjusted. Part of the default eye model."* The step's search for them went (and with it the "found by the step" of [D161](161-the-lid-corners-found-and-moved-by-hand.md)); every eye model has them, the typical ones until a person moves them. Measured on the rendered eyes through the camera's lens (2026-11-20): the corners the step used to find itself were 0.1 to 0.3 iris diameters off, and with them the lid sphere went to its bound (16 mm) and each lid's elevation came out 5 to 6° low; with the typical corners they are 6 px off, fixed ([D160](160-the-lids-held-to-a-sphere-on-the-model.md)).
