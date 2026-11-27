# D123. A reference eye position, with its images, from the frame placed on

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand), [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)
- **Was cited as:** PLUGINS-SPEC 8.8.1 decision 8 (before the log)

The draft's question 8: the frame's image kept with the calibration file, a picture per eye beside it, so that the placement can be looked at and changed later without the video? (Calibration files held numbers only.)

The PI's answer, with the zero: the frame placed on can be marked as the subject looking at zero (*The subject looks at the zero position on this frame*), and the calibration keeps every image of it; the globe stays where placed, and the zero sets the camera's azimuth and elevation seen from the eye so that the frame reads straight ahead, so gaze is right at zero whatever the center. Without a reference, numbers only. The images are kept as an 8-bit gray PNG per camera in the run (`images`, base64), so the zero can be looked at without the video, which a clinic may not keep; this is the one exception to *the cameras' images are not kept* in the calibration record ([8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)). Against the truth (rendered goggles, 0.045 mm per pixel): with the zero, gaze within 0.22° over ±15°. Related: [D117](117-by-hand-places-globe-cornea-and-kappa.md).
