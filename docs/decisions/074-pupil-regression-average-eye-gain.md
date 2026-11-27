# D74. The pupil regression's default is a linear map with an average eye's gain

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)
- **Was cited as:** PLUGINS-SPEC 8.8 decision 1 (before the log)

The draft's question 1: the pupil regression's default as a linear map with an average eye's gain at the pixel size at the eye (proposed), or the 3D eye model's own typical prediction, so that both kinds start from the same numbers? Either needs the camera's direction and the pixel size at the eye, which were the 3D eye model's settings (`calibration.gaze.eye_model.mm_per_px`, `.camera_azimuth`, `.camera_elevation`, `.direct_view`); they would become the view's, shared by every calibration.

Decided: a linear map with an average eye's gain: degrees per pixel from an average eye's size and the pixel size at the eye, the signs from the camera's direction, both the rig's ([8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration); first the view's settings); one target sets its offset. Built as `average_eye_map()` (`eye_model.hpp`): the slope at straight ahead of the eye model's projection of a point on a sphere (the pupil's 10.4 mm; 0.182 mm per degree, a 10.45 mm sphere through the cornea), inverted to degrees per pixel; in the model an ordinary linear fit centered on the input at the target, with `default: true`, so nothing else changes to apply it or to move it. On synthetic eyes its one target gave gaze within 0.3° at (6°, −4°) and (−8°, 5°). Related: [D73](073-every-calibration-has-a-default-model.md), [D75](075-dpi-default-an-average-eyes-gain.md).
