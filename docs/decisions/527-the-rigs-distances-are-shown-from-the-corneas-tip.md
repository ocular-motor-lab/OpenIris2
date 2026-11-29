# D527. The rig's distances are shown from the cornea's tip and kept from the eyes' centers

- **Date:** 2026-11-28
- **Who:** the PI (the rule); Claude for the details below
- **Spec:** [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

Two goals: the math is simplest from the eyes' centers of rotation (the head's frame, the models, the files); a person placing a subject can measure only
to the tip of the cornea. So the two are separated: everything is kept as it was, from the centers, and the interface shows and asks for the rig's distances
along x (the screen's, each camera's x, a light's forward place) from the cornea's tip, and draws the axes from there, so the cards and the drawing agree.

- **A declaration, not a special case.** `ParamDesc::shown_offset` (mm, 0 for most settings) says a number is shown as `kept - shown_offset` and typed as
  `typed + shown_offset`; the range, the default and `settings.get` are the kept ones. `settings.describe` carries it as `shown_offset`, so any client can do
  the same. The screen's distance (`rig.screen.distance`) and each camera's `x` declare the typical eye's tip, `typical_cornea_tip_mm()` = the default eye's
  `apex_mm()` = 13.5 mm; a light's forward place is drawn by the lights control with the same offset (its text is kept from the centers).
- **The typical eye's, not this subject's:** the rig is the same for every subject (8.14); a subject's cornea differing by a millimeter is the eye model's business.
- **Only x.** The tips are straight in front of the centers, so y and z are the same from either point.
- **Round numbers.** The default screen is 600 mm shown, so 613.5 kept (`kDefaultDisplayDistanceMm`; a test holds the two). A saved profile keeps its numbers
  and now shows 13.5 mm less in these places: the shipped profiles' cameras at x = 50 show 36.5, the default camera too (kept 50 mm from its eye's center).
- **The Rig drawing's axes start at the point between the typical corneas' tips** (the PI), and its screen is labeled from there. The camera card's readout
  is "N mm from the cornea".
- **Nothing saved changes,** apart from the default screen distance (13.5 mm farther from the centers): the head frame, camera poses, calibrations, recordings and
  the golden file are as they were.
