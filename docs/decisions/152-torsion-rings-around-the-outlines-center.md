# D152. Torsion's rings go around the iris outline's center

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13.1](../spec/PLUGINS-SPEC.md#8131-the-iriss-outline-from-the-eye-model-draft), [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern), [PLUGINS-SPEC 8.5.2](../spec/PLUGINS-SPEC.md#852-raw-torsion-and-torsion-in-3d)
- **Was cited as:** PLUGINS-SPEC 8.13.1 decision 2 (before the log)

Decision 2 of [8.13.1](../spec/PLUGINS-SPEC.md#8131-the-iriss-outline-from-the-eye-model-draft), the answer to the draft's second question: do the rings go around the outline's center (an iris that isn't centered on the pupil, and a pupil whose center shifts as it changes size, don't move them), or around the pupil's, as then? The draft recommended whichever measures torsion better on the test of the rendered eyes; in the eye model's frame, where torsion samples when there is a model, the model's outline and the pupil share an axis, and they differ only with a step that finds the iris in the image. The PI: *"I think iris center makes the most sense for the image computation."* With it, torsion splits into the raw rotation and the torsion in 3D from the eye model ([8.5.2](../spec/PLUGINS-SPEC.md#852-raw-torsion-and-torsion-in-3d)); since 2026-11-21 the raw rotation is read on the eye through the model too ([D228](228-torsion-only-with-an-eye-model.md)). Part of the draft of [D151](151-a-basic-iris-step-gives-the-outline.md).
