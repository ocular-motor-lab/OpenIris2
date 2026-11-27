# D64. An eye's other views are numbered after the eye, not named by camera

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 19.4](../spec/PLUGINS-SPEC.md#194-cameras-and-views), [PLUGINS-SPEC 15](../spec/PLUGINS-SPEC.md#15-open-questions)

Open question 3 of section 15 ("Column names with several views per eye"): with several cameras on one eye, each camera gives the eye a view ([D16](016-the-unit-of-eye-processing-is.md)), and the recording's columns need names for the views after the first. The spec put it as: *"For now a second view of an eye is numbered (`left_2_pupil_center_x`); naming it by camera (`left_cam1_…`) is the alternative."* It was settled on 2026-11-10, the day views were built (commit 041fc17, *"Views: any number per eye"*), with the numbering: an eye's first view keeps the plain names (`left_pupil_center_x`), its other views are numbered among the eye's views (`left_2_pupil_center_x`, `left_3_…`), and the sidecar gives each view's camera, eye and region. Naming by camera was not taken. The spec records no further reason; the numbering leaves one-camera-per-eye columns as they were.

The same numbering names a view's own subject settings (`<setting>.left_2`, [D65](065-subject-parameters-are-each-views-own.md)). Question 3 was removed from section 15 and its number is not reused.
