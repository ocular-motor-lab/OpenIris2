# D203. The model's camera follows the head as one rotation

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

**The model's camera follows the head as one rotation** ([8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head) part 5): `camera_turned` turns the model's camera seen from the globe by the rotation the poses gave it, in place of adding the angles' differences, which went 4.7° wrong for a 25°, 15° and 20° head turn before a camera 30° below. Next (the PI: *"wouldn't it be better to just use intrinsic and extrinsic matrices?"*): one pose type and one camera intrinsics for every frame, angles only where a person types or reads them, then the eye model's camera as a pose and the eye projected through the camera's lens, each parameter with a prior from flat to fixed.
