# D118. By hand takes one frame per eye; other frames only to look

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.8.1 decision 2 (before the log)

The draft's question 2: one frame or several? One frame per eye, the others only to look (*Follow the video*), or several frames placed together with the center fitted to all of them, since a frame with the eye turned 30° places it far better than one looking near the camera (the iris 35 px narrower than wide at 0.045 mm per pixel, against 4 px at 10°)?

The PI chose one frame per eye, the others only to look. The frame is the one at *Run* live (the subject opens the eyes wide so the iris's edge shows; the person can take another) and, on a file, the frame shown; each eye is placed on its own image, from the camera the eye model reads; a second camera on the same eye isn't placed, as the eye model has one geometry per eye. While placing, *Follow the video* draws the same model on the live or playing frames, each frame's pupil turning it, so that a placement that is right fits every frame, not only the one it was made on. Several frames placed together is not built. Related: [D117](117-by-hand-places-globe-cornea-and-kappa.md).
