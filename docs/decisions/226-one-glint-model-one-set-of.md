# D226. One glint model; one set of constants

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)

**One glint model; one set of constants** ([8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), [8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)): Calibrate by hand's start solves the eye in 3D through the lens (`globe_from_glint` on `eye_glint`, `center_for` Newton's method on where the globe shows), the orthographic `CorneaCamera` with its typical ratio gone (0.79 mm off over ±20° × ±15° on the rendered goggles, now 0.13 mm). The cornea's extent comes from the eye's shape and its iris (`cornea_cap_rad`; `Eye3D::iris_mm`, the subject's), not a fixed 50° in two places. π and degrees once (`kPi`, `kRadPerDeg`, `kDegPerRad`, measures.hpp), in place of each file's own; the simulated subjects' 0.15 s reaction once (`kSimulatedReactionS`, source.hpp).
