# D225. Gaze errors are angles; one display distance

- **Date:** 2026-11-21
- **Who:** the PI

**Gaze errors are angles; one display distance**: how far two lines of sight are apart is the angle between them (`fick_angle_between`), not the hypotenuse of their Fick angles' differences (1 / cos v too much horizontally above or below the horizon): the calibrations' errors and drift, the fixations' clusters and targets, the saccades' speed and amplitude. `calibration.display.distance` is declared once (`declare_display_distance`), its default `kDefaultDisplayDistanceMm`. 8.5.3 is built: placing stays in the image (the PI's decision), the 3D from the typed or default distance.
