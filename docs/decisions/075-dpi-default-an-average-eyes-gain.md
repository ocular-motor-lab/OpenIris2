# D75. DPI's default is an average eye's gain too

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start), [PLUGINS-SPEC 8.8.2](../spec/PLUGINS-SPEC.md#882-a-signal-the-eye-model-computes-gaze-from)
- **Was cited as:** PLUGINS-SPEC 8.8 decision 2 (before the log)

The draft's question 2: DPI's default as a typical gain for P4 − P1 (degrees per pixel at the camera's magnification), or nothing until a grid is fitted?

Decided: an average eye's gain too: how far P4 − P1 moves per degree in Le Grand's eye (the rendered eyes' model), at the pixel size at the eye; one target sets its offset. The rendered eyes test how close it comes. Built with a radius of 6.5 mm (`dpi::kP4P1AverageRadiusMm`), measured on the rendered eyes: P4 − P1 moves 0.114 mm per degree in Le Grand's eye, the same way as the pupil (0.182 mm per degree, a 10.45 mm sphere through the cornea), linear within 1 % over ±6°; a test checked it to 3 %. On rendered eyes its one target gave gaze within 0.25° at (4°, −3°) and (−5°, 4°), with no grid (the spec's current figure is 0.5°). The rendered DPI profile got its camera's view settings (0.0255 mm per pixel, seen directly).

On 2026-11-24 the 6.5 mm constant became the geometry of the subject's eye, from its cornea and lens: 6.43 mm in Le Grand's eye ([D273](273-dpi-reads-the-populations-lens-p1.md)); the default is the subject's eye's, the rendered eyes' Le Grand's by default, and one target sets its zero. Related: [D73](073-every-calibration-has-a-default-model.md), [D74](074-pupil-regression-average-eye-gain.md).
