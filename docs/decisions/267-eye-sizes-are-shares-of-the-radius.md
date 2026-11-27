# D267. The sizes an eye has are shares of its radius, not millimeters

- **Date:** 2026-11-24
- **Who:** Claude, in the eye-population work with the species session
- **Spec:** [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

The limits the code puts on an eye's shape are shares of the globe's radius, so that a mouse's eye, a few mm across, is an eye and not refused: the pupil's distance from the center within 0.4 to 1.4 of the globe's radius (`EyeShape::kMinPupilShare`, `pupil_in_range`; the fit keeps the pupil within them, a hand's shape and the by-hand slider are checked against the population's), and the cornea's center keeps a twentieth of the pupil's distance from the pupil and from its sphere's edge. The cornea's center kept **half a millimeter** from them before: a margin that is nothing in a human eye and most of a mouse's. The first form of the sentence (the commit that introduced the eye populations) bounded the fit's pupil fraction by the share and checked the by-hand shape and slider against the population's `R`. Related: [D271](271-the-eyes-priors-as-ratios-the.md), [D266](266-pupil-range-in-the-eye-population.md), [D270](270-r-is-the-globes-radius-the.md).
