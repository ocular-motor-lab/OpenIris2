# D350. The hardware ROI and the eye regions stay separate

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view)

The hardware ROI and the eye regions stay separate, for one camera per eye or one for both: the ROI is the camera's, fixed for consistent videos and frame rate; an eye region is where the eye steps look within it (separating the eyes, leaving out a shadow). Regions are drawn on the sensor and cut to what the camera sends; automatic ones are all of it, or its halves.
