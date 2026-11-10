# rendered: eyes ray traced from a physical eye model

The source `rendered`: two cameras, one eye each, rendered by ray tracing Le Grand's eye (both
corneal surfaces with refraction, the lens for P4, a textured iris fixed to the eye so torsion
turns it, a variable pupil, lids that follow the gaze and blink, eyelashes) under infrared LEDs,
with exact ground truth: the pupil as seen through the cornea, P1 to P4, gaze and torsion. Presets
for the camera (`source.rendered.setup`: goggles, headset, desk, dpi, custom) and the lights
(`source.rendered.lights`: one, two, ring, coaxial, custom). The design and what the tests
measured: [RENDERED-EYE-SPEC](../../docs/spec/RENDERED-EYE-SPEC.md). The built-in profile
"Rendered eyes, ray traced" uses it.

For tests and validation; it needs nothing beyond the core. Without the plugin, a profile that
names the source `rendered` still reads as a valid profile, and loading it says the source type is
unknown and which plugins didn't load.

`openiris2-render --out DIR [--setup …] [--lights …] [--gaze h,v] [--overlay] [--bench N]` writes
frames as image files with their ground truth drawn on them, and times the renderer.

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `rendered_eye.hpp`, `rendered_eye.cpp` | the renderer, its ground truth and the source |
| `openiris2-render.cpp` | the tool |
| `tests/test_rendered_eye.cpp` | repeatability, and the pipeline's pupil, glints and torsion against the truth |
