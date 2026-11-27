# D355. Calibration gets a band of its own in the Data pipeline; boxes say what they run on

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [PLUGINS-SPEC 19.4](../spec/PLUGINS-SPEC.md#194-cameras-and-views)

**Calibration gets a band of its own** in the Data pipeline, between *every frame* and *after each sample*, in its own color: its every-frame step and its procedures together. **Boxes say what they run on**: the source its cameras, an eye step how many images, a calibration which eyes.

From UI-SPEC 4: what each box runs on is written under its title (2026-11-10, PLUGINS-SPEC 19.4). An eye step's count of images was first written as a line of its own ("× 2 images, one per eye", "× 6 images, 3 per eye", "× 1 image, right eye only"); the PI, 2026-11-19, moved it to the step's image input, where it belongs: *Eye image × 2*, "× 6, 3 per eye", "× 1, right only". A frame-set step runs once per frame and says nothing. The same day the boxes and cards lost their step numbers ([D403](403-no-step-numbers-on-boxes.md)) and models got their own color ([D404](404-models-have-their-own-color.md)).

Revised by [D405](405-a-calibrations-every-frame-step-is.md).

Revised by [D405](405-a-calibrations-every-frame-step-is.md). The every-frame step is in the top row, after the eyes; the band keeps what fits the models.
