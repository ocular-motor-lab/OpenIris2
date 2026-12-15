# OpenIris 2: P4, the fourth Purkinje image

**Status:** draft, 2026-12-03. Tracking checked on three of Ryan's recorded calibration sessions (P1 and P4 within 0.04 px of his CR1 and CR4 in the median, found in 90-98 % of the frames he has); calibration on them waits for the rig's geometry.

**Credit.** The method is **Ryan Ressmeyer's**: the OpenIrisDPI plugin for OpenIris
(`ryan-ressmeyer/OpenIrisDPI` on GitHub, branch `master`, commit `71785d4`; Horwitz lab, University
of Washington, and Yates lab, UC Berkeley), described in

> Ressmeyer, R. A., et al. "OpenIrisDPI: An open-source digital dual Purkinje image eye tracker for
> visual neuroscience." *Journal of Neuroscience Methods* (2026): 110693.

The stages here are a **new implementation** in OpenIris 2's style, written from a reading of that
plugin's code and its wiki (*Algorithm and Parameters*). No code was copied.

## 1. What P4 measures

A light on the eye makes four reflections, the **Purkinje images**: P1 from the front of the
cornea, P2 from its back, P3 and P4 from the front and back of the lens. P1 is the bright corneal
reflection every infrared tracker sees (the "glint"). P4 is about 100 times dimmer, a little smaller,
and is seen through the pupil. When the eye **translates**, P1 and P4 move together; when it
**rotates**, they move by different amounts. So **P4 − P1** measures eye rotation while ignoring
small head or camera movement. That is what makes dual Purkinje imaging precise (Ryan reports
sub-arcminute precision at 500 Hz).

**In OpenIris 2 P4 is not a tracker of its own: it is one more thing the eye model sees.** The core's eye
model (`oi.gaze.eye_model`) fits a 3D eye to what the cameras see: the pupil, and the lights' reflections on
the cornea, which are P1. With P1 and P4 both in the pipeline, the fit also takes P4, the image the cornea and the
lens make of the light together: one more reflection the fitted eye predicts, with the lens as one more part
of the eye the population gives (9). Gaze is still the line of sight of that eye. The profiles that use it
are the ones named "DPI …" (6): the name is a kind of rig, not a component.

Ryan's plugin finds, per eye and per frame: the pupil (to know where P4 can be), P1 and P4. It
doesn't calibrate: the P4 − P1 signal is turned into degrees downstream (in his setup, gains,
offsets and a rotation in a separate analog-output program).

## 2. Ryan's method, step by step

In his order (the wiki's "Algorithm and Parameters" page and the C# code agree):

1. **Smooth** the eye image with a Gaussian blur (`BlurRadius`, 2 px).
2. **Rough pupil center:** pixels darker than `PupilThreshold` (30); centroid of those pixels on a
   downsampled image.
3. **Pupil fit:** in a circle of `PupilSearchRadius` (200 px) around the rough center, find the edge
   pixels of the dark region and take their **convex hull**. The hull bridges the notches and holes
   that P1 and P4 cut into the dark pupil. The pupil is the ellipse with the same first and second
   moments as the filled hull (`Moments`, the default), or an ellipse fitted to the hull's points
   (`EllipseFit`).
4. **P1:** in the same circle around the pupil, the centroid of pixels brighter than `P1Threshold`
   (245) on a downsampled image gives a rough P1. A square of half-width `P1RoiRadius` (40 px)
   around it gives the exact position: the centroid of brightness above the threshold, and the
   spot's size from its second moments. P1 is "not found" when the spot's smaller diameter is below
   `P1MinDiameter` (5 px).
5. **P4:** blank out the P1 square, keep only the inside of the pupil (the hull, eroded by
   `PupilMaskErodeRadius`, 3 px, so bright iris pixels at the edge don't count), and take the
   **brightest pixel** as the rough P4. Refine it in a square of half-width `P4RoiRadius` (15 px):
   centroid of brightness above the **pupil threshold**. P4 is "not found" when its smaller
   diameter is below `P4MinDiameter` (0.5 px), or when P1 wasn't found.

Outputs: the pupil ellipse, P1 and P4 (center, size, angle), and a quality of 50 % per
reflection found. The wiki warns that P4 is the brittle step: any pixel in the pupil brighter than
P4 (a stray reflection, iris peeking in at the edge, P1's halo) is taken for P4.

## 3. In OpenIris 2: four steps

Ryan's plugin is one function. Here it becomes four steps of the profile's eye pipeline, all the core's
([PLUGINS-SPEC 18](PLUGINS-SPEC.md#18-steps-and-connections)): the rough center and the pupil, P1, and P4,
each connected to the others by what it reads, and each replaceable on its own
([PLUGINS-SPEC 2](PLUGINS-SPEC.md#2-one-rule-inputs-and-outputs)). A profile has P4's step when it wants P4 (6).
The steps, in the order they run:

| Step | Ryan's step | Requires (can use) | Provides |
|---|---|---|---|
| `oi.pupil_approx.blob` | 2. rough center | — | `oi/pupil_approx/center`, `oi/pupil_approx/size` |
| **`oi.glints.blob`** | 4. P1 | (`oi/pupil_approx/center`) | `oi/glints` (P1, the first; `glints_center` is P1) |
| `oi.pupil.centroid` | 3. pupil fit | (`oi/pupil_approx/center`, `oi/pupil_approx/size`) | `oi/pupil/center`, `oi/pupil/size`, `oi/pupil/ellipse`, `oi/pupil/contour` |
| **`oi.p4.blob`** | 5. P4 | `oi/glints` (P1: `glints_center`), `oi/pupil/center`, `oi/pupil/size` (`oi/pupil/ellipse`) | **`oi/p4`**, **`oi/p4/predicted`**, **`oi/p4/minus_p1`** |

- **The rough center** is the existing first-pass stage: the same idea (centroid of dark pixels on
  a coarse grid), and it shares the pupil threshold.
- **P1 is a glint,** found by `oi.glints.blob` (Ryan's P1 method, see 7), before the refined pupil (neither reads the other, so the profile's
  order decides). It searches around where the rig's light puts it, or around the rough pupil center instead of the fitted one
  (7). It is the first of `oi/glints` (all its glints are P1s), so everything that knows glints works with no change: the app draws it, and
  a pupil-to-glint calibration can use it. `oi.p4.blob`, `oi.eye.center` and the eye model with P1 and P4 in its pipeline read it as the center of the glints' pattern
  (`glints_center`; with the one light a rig with P4 has, that light's reflection). [D290](../decisions/290-one-glint-detector-p1-is-the.md)
- **The pupil** is the core's pupil step, with Ryan's idea in it: the pupil is convex, so a ray to
  its edge that stops well inside the convex hull of the others met a reflection over the pupil,
  and that edge counts as unseen; it also passes a glint inside the pupil (P1 often is) and gives
  the ellipse from its area's moments, as his Moments fit does. On the rendered eyes it is 4 to 20
  times closer to the true center than the hull of the dark pixels in a search circle, which any
  dark pixel in the circle widens (7). [D478](../decisions/478-dpi-uses-the-cores-pupil-step.md)
- **P4 comes last,** because it reads both the pupil (where to look) and P1 (what to ignore): its
  connections put it after them. It reads the pupil through its outputs, so it works with any pupil
  step it's connected to: with an ellipse it uses the ellipse, otherwise a circle of the pupil's
  diameter.
- **P4 − P1** is its own small output, so the Monitor can plot it and remote
  clients can take it by ID without computing it.
- **The eye's center from P1 and P4** (`oi.eye.center`, 9) is a fifth step, for the slip.

Each stage smooths only the part of the image it reads. A shared blurred image waits for image
outputs ([PLUGINS-SPEC 3.2](PLUGINS-SPEC.md#32-images)).

## 4. The `oi/p4` outputs

Definitions in [docs/outputs/oi/p4.json](../outputs/oi/p4.json) and [docs/outputs/oi/p4/](../outputs/oi/p4/), generated with the core's
(`openiris/outputs.hpp`: `oi::out::P4`, `P4Predicted` and `P4MinusP1`). All per
view, in image pixels. The eye model gives its own model, `oi/eye/model`, with P4 in it when P1 and P4 are in the pipeline (9).

| ID | Fields | Status |
|---|---|---|
| `oi/p4` | `position` (point, px), `size` (area, px²), the format of a glint's (`oi/glints`), and `level` (gray level: P4's level for the frame, also with no P4 found, 7) | `good`; `failed` when no spot, or P1 missing; the pupil's status (`no_pupil`…) without a pupil |
| `oi/p4/predicted` | `position` (point, px): where P1 and the pupil put P4, where it's searched (7); `search` (px): the diameter of the circle it is searched in | `good`; `not_measured` without P1 or a pupil |
| `oi/p4/minus_p1` | `minus_p1` (point, px): P4 minus P1 | `good` when both are; else the first one's problem |

- **Position:** the centroid of the spot's brightness above its level (for P1 the glint threshold; for P4 the average brightness of the smoothed
  pupil pixels it is searched in plus the P4 threshold, worked out every frame, 7), sub-pixel; P4's on the smoothed image resampled four times finer (7).
  Image coordinates, pixel centers at integers ([SPEC 9.1](SPEC.md)).
- **Size:** the area of the spot's moment ellipse, π/4 × major × minor, in px² of the sensor's frame (as a glint's `size`, `oi/glints`, and the pupil's
  area), where each axis is 4 √λ of the brightness-weighted second moments. For a uniform disk this is its own area; for a Gaussian spot of width σ,
  4π σ². Measured on the frame's own pixels (the finer resampling is for the position only), so nothing is rescaled.
- Recording columns: `left_p4_position_x`, `left_p4_size`, `left_p4_level`, `left_p4_minus_p1_x`, `left_p4_predicted_position_x`… (P1 is the first of the glints', in their columns). A profile's record list takes them like any output's (`oi/*`, or the default: every output).
- `oi/p4/predicted` is worked out from P1, the pupil and the eye model, which a recording has, and it is there to be drawn (the cross, the search circle, the zoom's fallback): the app draws only what an output carries ([PLUGINS-SPEC 21](PLUGINS-SPEC.md#21-turning-plugins-on-and-off)).
- Ryan's spot angle and elongation are not kept (nothing used them); a later facet can add them.

## 5. Settings

In pixels, like the other built-in stages for now (PLUGINS-SPEC 10 asks for mm; that waits for
every view's scale). **Subject** settings are per eye and shown in the Eyes tab; the rest are advanced.

| Setting | Ryan's | Default | Role | Used by |
|---|---|---|---|---|
| `pipeline.pupil.threshold` | PupilThreshold | 60 (profile: 30) | subject | approx, `oi.pupil.centroid` (the pupil's only: P4 has its own, below) |
| `pipeline.glints.threshold` | P1Threshold | 230 (profile: 245) | subject | `oi.glints.blob` (P1) |
| `pipeline.glints.blob.*` (`blur`, `min_diameter`, `max_diameter`, `max_count`, `pick`, `search`, `search_radius`) | P1MinDiameter… | as [plugins.md](../plugins.md#oiglintsblob) | subject: size, search radius | `oi.glints.blob`: Ryan's P1 settings, the core's (7); the P4 profiles: `max_count` 1, `search` model; the real rig's: `blur` 2, as Ryan's (the core's is 0) |
| `pipeline.p4.blob.threshold` | (new) | 10 gray level | subject, per eye (zoom on P4) | `oi.p4.blob`: P4's level, gray levels above the average of the smoothed pupil pixels it is searched in, worked out every frame (7) |
| `pipeline.p4.blob.blur` | BlurRadius | 1 px | advanced | `oi.p4.blob` (P1's is `pipeline.glints.blob.blur`) |
| `pipeline.p4.blob.min_diameter` | P4MinDiameter | 0.02235 mm | advanced | `oi.p4.blob` |
| `pipeline.p4.blob.max_diameter` | (new) | 0 (none) | advanced | `oi.p4.blob`: a wider spot (P3) isn't P4 (7) |
| `pipeline.p4.blob.edge_margin` | PupilMaskErodeRadius | 0.1341 mm | advanced | `oi.p4.blob` |
| `pipeline.p4.blob.p1_exclusion` | (P1RoiRadius) | 1.788 mm | advanced | `oi.p4.blob` |
| `pipeline.p4.blob.search` | (new) | model (synthetic profile: anywhere) | advanced | `oi.p4.blob`: where P4 is looked for, the core's search as P1's: around where P1 and the pupil put it (`model`), around the pupil, or anywhere in the pupil (7) |
| `pipeline.p4.blob.search_radius` | (new) | 1.5 mm | subject, per eye | `oi.p4.blob`: P4 is searched this close to where P1 and the pupil put it (or to the pupil), in mm at the eye; the same setting as P1's (7) |

The pupil threshold is the pupil's alone (in Ryan's plugin it is also P4's background level; 7 says why P4 has a level of its own). **The default of the P4
threshold is 10, with the smoothing at 1 px** (D600): the P4 of Ryan's real rig is faint and 1-2 px across, and with 20 and
smoothing 2 it was missed in about 4 % of the first recorded session's frames; the rendered P4 eyes (the realistic profile's pupil averages about 10 gray, so P4's level is about 20) are found at it too, and the
profiles leave both at the default. Five of the subject settings are the five sliders of Ryan's
quick settings; the others are P1's size range, for cameras that see the lids, where
the light saturates the skin, and P1's and P4's search radii around where they should be, each
drawn around its place on the Eyes tab while it's set.

## 6. Profiles that use it

Three, each a profile like any other, listed with the others while the `dpi` plugin is on: all are that plugin's
([plugins/dpi/profiles/](../../plugins/dpi/profiles/), a plugin that brings only profiles and the tests that run them: it is off until someone turns it on,
[PLUGINS-SPEC 22.4](PLUGINS-SPEC.md#224-profiles-from-plugins), [D599](../decisions/599-the-dpi-profiles-are-the-dpi-plugins.md)); the real rig's also needs the Spinnaker plugin's cameras.
Each has P4's step and the eye model, which read P1 and P4 as they are in the pipeline, both the core's. "DPI" in their names is the kind of rig they are for (a camera with a high magnification and one light),
nothing in the engine is named after it.

**"DPI binocular rig"**, for a real rig:

- **Source:** Teledyne cameras (Spinnaker), 500 Hz, one camera per eye (Ryan's "Spinnaker Dual
  Camera"). Which camera is which eye: `source.spinnaker.cameras.camera0.serial` and `camera1.serial`
  (empty: the order Spinnaker lists them); set them and save the profile under your own name.
- **Pipeline:** `oi.head.fixed` before the eyes; `oi.pupil_approx.blob` → `oi.glints.blob` → `oi.pupil.centroid` →
  `oi.p4.blob`. The slip's steps (`oi.eye.center`, `oi.head.slip`, the slip estimator) are there to add, off by default.
- **Settings:** Ryan's defaults (pupil threshold 30, P1 threshold 245, the rest as in 5). P4's threshold and smoothing are left at their defaults (10 above the pupil's average, 1 px), which the first recorded session
  needed (D600).
- **Calibration:** `oi.gaze.eye_model`, with P1 and P4 in the pipeline: the 3D eye model with P1 and P4 (9), 9 targets at ±8°; no correction
  unless chosen (PLUGINS-SPEC 8.5).
- **Monitor:** P4 − P1 (`oi/p4/minus_p1`) and the pupil.

**"Synthetic DPI rig (basic)"**, to try the pipeline without a rig: the synthetic eyes with P4 turned on
(`source.cameras.synthetic.p4`), at 500 Hz. The synthetic eye's glint is P1; P4 is a dim spot near the
pupil's center that moves almost as much as the pupil, while P1 moves half as much, so P4 − P1
follows the eye's rotation (the synthetic eyes don't shift). The eyes are small (pupil radius 28 px, spots
about 3 px across, 25 px apart), so the profile sets smaller values than Ryan's: search radius
80 px, smoothing 1 px, P1 threshold 200 and minimum 1 px, P1
exclusion 8 px. Same pipeline, calibration, Monitor and Eyes tab as the rig's. P4 is off in the other synthetic
profiles (ordinary infrared trackers rarely see it), so their results don't change.

**"Synthetic DPI rig (realistic)"**, with exact ground truth: the core's rendered eyes' `dpi` setup (the bench: ray-traced
eyes, a camera straight ahead at about 39 px/mm, one LED), so P1 to P4 come from the cornea and the
lens as in a real eye, and the eyes look at calibration targets. 100 Hz on a 432 × 336 region
per eye, which holds the pupil (about 190 px across) wherever it moves, at ±8° too.
At the renderer's default exposure (0.8 ms) P3 and P4 saturate in their centers, which Ryan's
method doesn't expect, so the profile halves it (0.4 ms): only P1 saturates, P4 peaks at about
150 gray levels, the iris is about 55 and the pupil about 10 (pupil threshold 30, Ryan's default; P4's level is the pupil's average, about 10, plus the P4 threshold's
default 10: about 20).
Search radius 110 px (P1's, without the light). P3 stays as
bright as P4 and wanders across the pupil with the gaze, closer to P1 than P4 on some frames and
farther on others, so no P1 exclusion separates them; it's wider than P4 (about 10 px against 5), so P4's maximum
width (7 px) sets it aside, and the exclusion (20 px) only covers P1 and P2. Calibration:
the eye model with P1 and P4 in the pipeline, as the rig's.

## 7. Differences from Ryan's plugin

Carried over: the whole method of 2, with Moments as the pupil fit, his defaults, and his rule that
P4 needs P1.

Changed, on purpose:

- **Split into stages** (3), each reading the others through outputs.
- **P1 is the core's glint detector.** Its method is Ryan's P1 method, kept whole in `oi.glints.blob` and
  generalized to every light's glint ([plugins.md](../plugins.md#oiglintsblob), PLUGINS-SPEC 8.5.3); P1 has no outputs of its own ([D290](../decisions/290-one-glint-detector-p1-is-the.md)).
  What differs from Ryan's:
  - **Searched where the rig's light puts it** (`pipeline.glints.blob.search` = `model`; the P4 profiles say so; the core's own default is `pupil`), not
    around the pupil: the eye model predicts the reflection of each of the rig's lights on the cornea (`eye_glint`, the law of reflection toward the
    camera through its pinhole; PLUGINS-SPEC 8.5.3), on the eye in 3D whose pupil shows at the rough pupil center, where the globe is (the model's when a
    calibration found the eye, by hand included; before one, the default eye model; moved by the head and the slip when the profile has those steps).
    The search circle is `pipeline.glints.blob.search_radius` (mm at the eye, the globe's scale; 3 mm) around that place, and P1 is the region reaching
    into it nearest the place (`pick` = `nearest`: of those with a quarter of the most light there); none there, it looks around the pupil too. With
    several lights that reach the eye the arrangement of their reflections is laid on the regions together and each fitting one is in the slot of its light (slot k is light k); P1 is
    their pattern's center. On the rendered goggles the place is within 0.3 mm of the true P1. A rig that doesn't match the images (lights or a camera entered
    wrong) shows as P1 not found where the model says. The synthetic basic profile's eyes are drawn, not traced, so their P1 follows no light: it
    keeps `search` at `pupil`. No lights in the rig: around the rough pupil center. The prediction is no output; the interface works it out where
    it draws. [D479](../decisions/479-p1-looks-where-the-light-puts-it.md)
  - **The first glint can be the largest region** (`pick` = `largest`), not the centroid of every bright pixel (`all`, Ryan's rule, a choice):
    any other reflection above the threshold (a saturated P4, a second light) pulls Ryan's centroid away from P1. By light, not by blocks: P1 saturates, where a lit fleck of skin or iris barely passes the threshold.
  - **A size range** (`min_diameter`, `max_diameter`, per eye, one range in the Eyes tab's Advanced drawer: *Glint size*). Ryan's has only the smallest. On a camera that
    sees the lids (the goggles; phone videos) the light saturates the skin and patches of the sclera, the largest bright regions near the pupil, so a
    region wider than the largest glint isn't one. The regions are seen whole: blocks a lash apart join, and blocks beyond the search
    circle count (a region it cuts isn't judged by its part inside). On the rendered goggles P1 is about 10 px (0.45 mm) across and lit skin up to 30 (1.3 mm), so 20 px
    (0.9 mm) finds P1 on every frame without the lights' help (40 px, 1.788 mm, misses some); with them, 40 px does. The sizes are settings in mm at the eye, as the
    globe in view scales them; the pixels here are at the rendered camera's 0.0447 mm. [D480](../decisions/480-p1-size-range-whole-regions-largest.md)
  - **Measured on its own pixels, with no measuring window:** only those of its region's blocks and of the blocks touching them (its rim), read
    where they are. Ryan's measures everything bright in a square of half-width `P1RoiRadius` (40 px), which assumes P1 is alone there (the square is what kept the
    rest out, and cut a glint larger than itself); with the lids and the sclera in view, lit flecks in the square make P1 wider than it is. The region
    already says which pixels are the glint's, and `max_diameter` how wide one can be, so there is no setting for it. With `pick` = `all`, all the regions that
    can be P1 are measured together, as his. P4 the same: its own connected spot (the pixels above its level joined to its brightest pixel, inside the
    searched part of the pupil), not a square of half-width `P4RoiRadius` (15 px) around it, so a P3 or a stray bright pixel nearby that isn't joined to it doesn't
    count; a P3 that is joined makes a spot wider than `max_diameter` and is set aside. On the rendered eyes P4 is within 0.06 px of the truth, P1 within 0.15.
    [D292](../decisions/292-no-measuring-radii-a-glint-and.md)
- **The pupil is the core's** (`oi.pupil.centroid`), with his idea in it: the convex
  hull, here of the rays' ends, sets aside a ray stopped by a reflection over the pupil (more than
  1 px, or 3 % of the radius, inside the hull of the others), and the edge behind it is unseen. The
  rays start inside what's seen of the pupil and stop at its edge, so a dark patch beyond it can't
  widen the pupil the way it widens a hull of every dark pixel in a circle; each pixel of a thin
  band at the edge counts by its gray level (sub-pixel), and the ellipse comes from the area's
  moments, as his Moments fit. Its quality is the share of the rays that see the edge. Ryan's had
  none.
- **Second moments** use the standard eigenvalues; Ryan's formula drops a factor of 4 on the cross
  term, which only matters for tilted, elongated spots.
- **P4's mask** is the pupil ellipse shrunk by the edge margin, not the eroded hull polygon (the
  stage reads only outputs); P1 is excluded as a disk of `p1_exclusion` around P1, not a square.
- **P4 must lie inside the pupil.** Its spot, the pixels of the smoothed image above
  its level connected to its brightest pixel (P1's disk left out), must not reach outside the
  pupil at all: one that does is the iris at the pupil's edge or a reflection half on the iris (P1
  on the pupil's edge, when P1 was found elsewhere), and would be taken for P4 over the iris. It's set
  aside, all of it, and the next brightest tried. Ryan's edge margin alone doesn't do this: a
  reflection on the edge shows inside the margin. On the smoothed image, a set-aside spot takes
  its halo with it; the price is
  that a P4 within about the smoothing of the edge joins it and is left out, where the edge margin
  would cut it anyway. [D481](../decisions/481-p4-must-lie-inside-the-pupil.md)
- **P4 has its own level, relative to the pupil's brightness** (`pipeline.p4.blob.threshold`). Ryan's P4 reads the pupil threshold as its background level: one number for two
  jobs. The pupil threshold is tuned for the pupil's edge (between the pupil and the iris), so P4's level would move whenever the pupil's brightness moved (the room's light,
  the exposure, the gain). P4's level is the mean of the smoothed image over the pixels P4 is searched in (the pupil shrunk by the edge margin, P1's disk left
  out: the same pixels `kSearched` marks), worked out every frame, plus the setting, in gray levels above it. An offset, not a ratio, and the mean, not the median.
  The level is P4's background everywhere: nothing above it, no P4; the spot is the pixels above it joined to the brightest; the
  centroid and second-moment weights are the brightness above it. `pipeline.pupil.threshold` is the pupil's alone, and `oi.p4.blob` doesn't declare it.
  **The default, 10 (D600), is what the faint P4 of the real rig needs** (1-2 px; at 20, with the smoothing at 2, it was missed in about 4 % of the first recorded session's
  frames); the rendered P4 eyes, whose pupil averages about 10 gray (the realistic profile at 0.4 ms), have P4's level at about 20 there; on the
  rendered goggles (pupil about 29 gray) it is about 39. The mean includes P4's own pixels, a spot of a few pixels in a pupil of thousands, which moves it by a
  tenth of a gray level at most. The Eyes tab shows it as a subject slider with a **zoom** preview (UI-SPEC 8.2): a window 1.5 mm across around P4, or around where it should be when none is found, magnified in the corner
  of the image farthest from it, the pixels above the level tinted and the pixels the search leaves out veiled blue: beyond the pupil shrunk by the edge margin, and P1's disk, read from the pupil's ellipse, P1 and the two settings the
  preview names (not the spots set aside, which depend on the frame; and P1 as the first glint, which is the pattern's center with one light). A plain tint couldn't: its level is a setting, and P4's moves with the frame's mean, so the
  level is given by the stage, as `oi/p4`'s `level` (also on a frame with no P4; NaN without a pupil or P1), and the interface draws that number, not
  one of its own. Why no P4 was found is the status (`no_pupil` without a pupil, `failed` without P1 or a spot): there is no label of the reason (D520). On the realistic and the basic
  profiles P4 is found on every frame of runs of 12 to 90 s (the P3 set aside first on a few), so none of these shows there unless a setting is moved. The test with the pupil at 5 to 100 gray levels (`tests/test_p4.cpp`) finds the same
  P4 within 0.1 px at each. [D294](../decisions/294-p4-has-its-own-level-relative.md), [D295](../decisions/295-p4-a-resampled-centroid-three-tries.md)
- **P4 is searched where it should be** (`pipeline.p4.blob.search_radius`, 1.5 mm, with P1's search: `search` model, pupil or anywhere, the size in mm), not
  anywhere in the pupil: P4 is dim, and anything brighter in the pupil would be taken for it. In a
  typical eye (Le Grand's, as the rendered eyes trace it), P4 − P1 turns on a sphere of 6.4 mm as
  the pupil turns on its own 10.4 mm (the eye model's average eye, PLUGINS-SPEC 8.8), and moves 1.76
  times P1's offset from where the cornea's center shows, the other way: P1 says where the light
  is, so the place (`p4_predicted`) needs from the rig only where the eye's center of rotation
  shows. The 6.4 mm and the 1.76 are worked out from the subject's eye's cornea and lens (`EyePopulation::purkinje`, PLUGINS-SPEC 8.5.4); a fit on the
  rendered goggles over every light layout (one LED, two, a ring,
  one at the camera), gaze over ±20° × ±15°, gives 6.5 and 1.73, within 2 % of them, and holds on the DPI bench's camera too. The center is where
  the eye's globe shows (`globe_in_view`, as for P1); an error there moves the place only 0.16
  times as much. Only P4's brightest pixel must be in the circle; P4 is measured on its own
  spot's pixels, so one near the circle's edge isn't cut, and it must still lie inside the
  pupil. The place is its own output, `oi/p4/predicted`, drawn as a faint cross, and the radius's
  circle around it while it's set. 0: anywhere in the pupil, as Ryan's (the basic synthetic profile:
  its eyes are drawn by their own rule, not traced). [D482](../decisions/482-p4-searched-where-it-should-be.md), [D285](../decisions/285-p4-looks-the-way-p1-and.md), [D273](../decisions/273-dpi-reads-the-populations-lens-p1.md)
- **No pupil, no P4:** with no pupil found, P4 takes the pupil's status (`no_pupil`…). Ryan's
  searched the whole circle instead.
- **No pupil, P1 anyway:** without a rough pupil center, P1 is searched in the whole eye region (`oi.glints.blob`: search anywhere).
- **P4 can have a maximum width** (`pipeline.p4.blob.max_diameter`, 0 by default: none, as
  Ryan's). Ryan's P4 is the brightest pixel in the pupil, and his wiki warns that anything brighter
  is taken for P4. P3, the reflection from the front of the lens, is larger than P4: with a maximum
  width, a brightest spot wider than it is set aside and the next brightest tried (up to three
  tries in all, with those reaching outside the pupil: a pupil has two or three bright patches). On the rendered eyes, where P3 is as bright as P4, this is what makes P4 reliable:
  without the 7 px limit, P3 is the brightest spot in the search circle on some frames and is taken for P4, and with it the eye model's calibration from P1 and P4 on the
  realistic profile is 0.12° at the targets (max 0.24°). What could replace it (the spot nearest where
  P4 should be, not the brightest; a narrower search circle) is not decided. [D295](../decisions/295-p4-a-resampled-centroid-three-tries.md)
- **P4's position is measured on a resampled image.** Measured on the pixel grid, the centroid of a spot a few pixels across is pulled toward the pixel centers by an amount that depends on where the
  spot falls in a pixel. On the smoothed image resampled four times finer (bicubic, Catmull-Rom: `Smoothed::sample`; `measure_spot`'s `up`) the error on the
  tests' P4 (a Gaussian of σ 1.5 px at 64 sub-pixel phases, through the same smoothing) is 0.003 px on average and 0.006 px at worst, with no
  noise; with 3 gray levels of sensor noise, 0.031 px (0.064 at worst), noise being then what is left. On the rendered
  goggles the worst error of P4 is 0.077 px: there the optics' own shapes, not the grid, set the floor. The spot is found and judged on the
  pixels (its connected pixels above the level, its size, `min_diameter`: a single hot pixel is a bump 1.3 px wide once resampled, and would pass), and only its
  position is measured finer, over the sub-samples of the pixels of the spot and those next to them (the edge between pixels reaches into those). P1, which
  `measure_spot` measures too, is left on the pixel grid, with the same pull. [D295](../decisions/295-p4-a-resampled-centroid-three-tries.md)
- **Smoothing:** a binomial kernel of the same width (radius 2: [1 4 6 4 1]/16, σ = 1 px against
  OpenCV's 1.1 px), with no OpenCV needed. P1's rough search uses block averages of the smoothed
  image, as his downsampling does: without the smoothing, one noisy pixel at the threshold pulls the
  rough position off P1.

Not carried over:

- **`EllipseFit`** (fitting an ellipse to the hull's points). Moments was his default and the more
  stable; an ellipse fit to the seen edge (which would also see past a lid) can come later.
- **`DsFactor`** (trading precision for speed by downsampling). The stages here run at full
  resolution, except P1's coarse search (2 × 2 blocks at the default radius).
- **Debug images** (the overview, pupil, P1 and P4 views). They wait for debug image outputs
  ([PLUGINS-SPEC 3.2](PLUGINS-SPEC.md#32-images)).
- **The `Cropping` setting:** OpenIris 2's eye regions and camera ROI do this.
- **The UDP client** (Python): OpenIris 2's remote clients take `oi/p4…` outputs by ID.
- **The IR safety script** in the repository: about the illuminator, not tracking.

## 8. What needs real data with P4

Tested only on synthetic images (`tests/test_p4.cpp`): an elliptical pupil (210 × 190 px) with an
anti-aliased edge, a saturated P1 (about 8 px across) and a Gaussian P4 (σ 1.5 px) at known
sub-pixel positions, with and without noise. Worst errors without noise: pupil center 0.005 px,
P1 0.03 px, P4 0.06 px (the usual sub-pixel bias of a thresholded centroid on a spot a few pixels
wide); with noise of 3 gray levels, mean errors under 0.05 px.

On the synthetic eyes with P4 (profile "Synthetic DPI rig (basic)"), over 4 s of eye movements with
noise: pupil within 0.06 px of the true area centroid, P1 within 0.3 px (mean 0.06 px), P4 within
0.2 px (mean 0.09 px); P4 − P1 spans 24 px horizontally. P1 is worst when it sits on the pupil's
edge, half on the brighter iris, which pulls its centroid. Ryan's defaults wouldn't work on these
small eyes (a P1 under 3 px across, smoothed below a 245 threshold); they assume a P1 well over
5 px across.

On the rendered eyes (profile "Synthetic DPI rig (realistic)", `plugins/dpi/tests/test_dpi_rendered.cpp`),
the stages alone on 240 images (1.2 s of movements, both eyes): pupil within 0.45 px of the true
centroid seen through the cornea, P1 within 0.16 px, P4 within 0.06 px, none missed; at the 18
target positions of a ±8° and a ±5° grid, P4 within 0.05 px. Through the tracker with the profile,
the same within 0.35, 0.15 and 0.05 px. In these images P3
is as sharp as P1 and P4 (the renderer's camera is a pinhole); a real high-magnification camera
focused on the pupil would blur it.

On the rendered goggles (an ordinary tracker's camera, 640 × 480, the whole eye and its lids in
view, one LED below; same test file), 20 frames of both eyes at the stages' defaults but P1 size
5–20 px: P1 within 0.55 px (it sits on the pupil's lower edge, half on the iris), P4 within 0.1 px;
P4 left out on one frame, 3.9 px inside the pupil's edge. With no largest P1, P1 is on the lit
skin or sclera on all 20. Where P1 is on the pupil's edge (16 frames), with P1 found elsewhere (not
excluded), P4 is still P4, never P1. Looked for where the light puts it, at the default P1 size
(5–40 px): within 0.55 px on all 20, the place within 0.3 mm of the truth; the largest region at
that size is wrong on 5. P4 searched where P1 and the pupil put it (the default 40 px): the place
within 0.03 mm of the truth, P4 within 0.1 px, on the same frames as anywhere in the pupil.
Through the tracker (the stages reading the rig, which the rendered source draws, the whole 640 × 480
image, before any calibration: the default eye model): P1 within 0.65 px, its place within
0.25 mm; P4 within 0.1 px, its place within 0.03 mm. On the DPI bench's camera, fixed to the world, through
the tracker with its profile and the eyes looking around: P1's place within 0.03 mm, P4's within
0.09 mm.
With the eye model calibrated by one target, `oi.head.fixed` and `oi.head.slip` (with `oi.eye.center`), the head
drifting 1.5 mm left and 1 mm down after it: the slip within 0.01 mm, P1's place within 0.02 mm and
P4's within 0.07 mm (without the slip step, 0.80 and 0.31 mm off).
Where P1, the pupil and the globe put P4, over 1,088 reflections (the goggles' four light layouts
and the DPI bench's camera, both eyes, gaze over ±20° × ±15°): within 0.20 mm of the truth.

To check on a real rig:

1. **Defaults:** thresholds, ROI radii and the 40 px P1 exclusion on real images, at both
   magnifications (Ryan's olDPI and ohDPI).
2. **P4 precision** against Ryan's plugin on the same video: the same frames through both, P4 − P1
   compared sample by sample. The core's pupil and the ellipse mask should change the pupil a
   little and P4 not at all.
3. **Speed** at 500 Hz with real image sizes. On a synthetic 480 × 400 eye image (a pupil about
   200 px across) with the default 200 px search radius, the P4 steps take 1.1 ms per eye image
   with the core's pupil (on the development Mac; `openiris_tests "[.timing]"`). At 500 Hz two eyes have 2 ms.
   Not profiled yet.
4. **Failure cases:** P4 near the pupil edge (set aside when its spot reaches outside it, 7),
   P1 crossing the pupil edge, eyelashes in the search
   circle, P1 and P4 overlapping (looking along the illuminator's axis).
5. **Calibration:** the three DPI profiles use `oi.gaze.eye_model` with P1 and P4 in the pipeline: the 3D eye
   model with P1 and P4 (9). Real
   data will tell whether the linear correction is enough and how far P4 stays visible. Ryan's
   calibrates outside the tracker.
6. **P4's maximum width** on real images, where P3 is large and dim; and whether a rig needs it.

## 9. Gaze from the eye model

*Built.* P4 is in the eye model's one fit (D590, 2026-12-03, from an experiment of the optics: what P1 and P4 can determine) and a mode of the core's `oi.gaze.eye_model` (D597), the one it takes when P1 and P4 are both in the pipeline (D602: no setting).

- **P4 is a mode of the 3D eye model, not a second calibration.** With P1 and P4 in the pipeline, the eye model reads P4 (the `oi/p4` output) as well as the pupil and the glints, and has everything the eye model has and will
  have: placing by hand, one target, the grid, the globe, the head and the slip. Its P4 part is `oi::eye_p4` (`src/core/eye_model/eye_p4.cpp`): the parameters, where P4 shows with the fitted eye,
  the record's P4 values, the gaze and the center for `center_seen_px`.
- **Two stages, as in every eye model:** the model's fit (one joint fit of the pupil, P1 and P4, below), then the regression of what is left, the eye model's second stage
  (`second_stage`, off by default, visible in the record, PLUGINS-SPEC 8.5.3). Nothing else corrects gaze.
- **The pupil stays required:** it places the globe (its place and scale) and kappa, as in every eye model.
- **P1 is the glint the eye model already has:** the cornea's front surface (the conic, [D619](../decisions/619-the-corneas-and-the-lenss-surfaces-are-conics-with-the-human-eyes-constants-none-of-them-fitted.md)) reflecting the light (exactly, through the camera; the pattern's center, `glints_center`), the cornea's center and
  radius free within the population's widths, the glint's offset fitted when the rig doesn't give its lights. The head moves it with the eye.
- **P1 and P4 are the same kind of thing: the rig's light traced through the eye's surfaces and seen by the camera where it really is** (`eye_purkinje`, `eye_trace`: the ray tracer the renderer
  draws with; `EyeSurfaces`: the anterior and posterior cornea, the iris's plane, the lens's front and back, conics about the pupil's axis: the human eye's asphericity, fixed, [D619](../decisions/619-the-corneas-and-the-lenss-surfaces-are-conics-with-the-human-eyes-constants-none-of-them-fitted.md)). P1 is the reflection at the cornea's front, P4 the reflection at the lens's
  back surface, seen back out through the lens and the cornea. Nothing is fitted for P4 but the lens's one number (below): no turn radius, no zero, no weight of P1 ([D620](../decisions/620-p4-is-the-lights-reflection-traced-through-the-eyes-surfaces-and-the-head-wanders-between-targets.md)).
  A head's move, a camera's place and a light's distance show in both images as the optics make them, so there is nothing to fit for them. In the fit the pupil, P1 and P4 are weighed by one noise rule, the pupil's own: `max(0.2 px, gain × 0.25°)` (about 1.4 px on the lab's rig); `kNoisePx` = 0.1 px is the weight of a frame's gaze solve only ([D622](../decisions/622-the-lens-is-one-number-the-pupil-is-traced-through-the-cornea-and-sits-off-the-axis-by-an-angle-and-one-noise-rule-weighs-every-measure.md)).
- **The lens is one number in the fit:** its back radius as a share of the eye's globe, with the population's share for the mean (0.524 for the typical eye) and a width of 30 % of it (`eye_p4::kLensBackSd`, a wide declared constant, not a spread of lenses; [D622](../decisions/622-the-lens-is-one-number-the-pupil-is-traced-through-the-cornea-and-sits-off-the-axis-by-an-angle-and-one-noise-rule-weighs-every-measure.md)). Its thickness and front radius are the population's scaled with the globe, the indices the population's, and the iris's plane is the lens's front, where the
  cornea shows the pupil the fit has. One light's P1 and P4 determine the cornea's center and one mix of the rest (the tables are in `openiris2-p4-optics`, `src/tools/p4_optics.cpp`). The populations' own widths on the lens are not read by the fit. Free and wide in thickness as well as the back radius, the lens scattered between eyes and sessions (thickness 3.2 to 6.3 mm against the population's 3.6) with the gaze error where it was ([D621](../decisions/621-the-head-is-a-slow-walk-and-the-fit-frees-what-it-had-held.md)); on the lab's sessions the one number comes out 3.6 to 4.0 mm (the typical eye's is 6.0 mm), which is not a lens: it takes up about 2 mm of P4's depth that the cornea, the indices (the infrared ones change P4 − P1 by 0.005 mm) and the lens as drawn do not explain. A lens's decentration or tilt is not modelled
  (the renderer does not draw it); tried on real data it moves P4 − P1's offset and its gain together, as turning the vector does, so it could not make the offset the data show with the gain they show.
- **The head's wander between targets.** A head is not still from one target to the next, but it is slow. With the glint in every eye and more than one target, each target's displacement of the head, y and z (mm) and roll (deg),
  shared by both eyes, is the previous target's (in the order the targets were shown) plus a step, from zero at the first; the fit's parameters are the steps, each with the prior width of 0.09 mm, 0.22 mm and 0.09° (what the lab's DPI
  sessions' heads do between targets) or the rig's tolerance (`rig.head_tolerance.y`, `.z`, `.roll`) where that is smaller (0 holds a dimension). The head is told from the eye's turn by what the head does not touch: where the pupil is against P1,
  and P4 against P1, are the same wherever the head is. So the eye the fit finds is the one those differences give, and the wander is a result, not an error taken up into the eye: `head.wander` in the head model says how many targets and, for
  y, z and roll, the displacements' rms about their mean beside the tolerance, and each target's displacement is what `residual_px` is measured with. With the wander the eye's size (the globe's scale),
  its kappa, its reach, P4's lens (one number) and the pupil's decentration (below) are the data's within their priors; the shape's fractions stay the population's. Without it (the pupil alone, one target) the fit is as it was.
- **The pupil's decentration.** With P4 in the fit the pupil is seen through the cornea as P1 and P4 are (the model's entrance pupil's straight image plus `eye_pupil_refraction`, the P1/P4 tracer's refraction of the iris's center: about 1 px, 0.04 mm, at the DPI rig's 29°, zero looking straight on), and it sits off the axis P1 and P4 follow, else the size, the lens and the pupil's place would share one number. The axis the model has is the cornea's and lens's (the optic axis); the pupil is on its sphere about the cornea's center of curvature (the entrance pupil's distance from it, 4.7 mm for the typical eye), turned off the axis by an angle fixed in the eye: `pupil_decentration_h` (to the subject's right) and `_v` (up), deg, in the eye (`Eye3D`) and in the record (`pupil_decentration_deg`, written when not zero). The prior is the population's (`pupil_decentration_deg`: nasal 2°, above 3.5°, 3° wide; Wildenmann and Schaeffel 2013, the abstract only: 0.14 to 0.18 mm nasal and 0.27 to 0.30 mm above, against the corneal center), the left eye's nasal to the right and the right's to the left. It is a vector fixed in the eye (`eye_pupil_shift`, with the pupil's size term), so the projection (`eye_project`), its inverse (`eye_pupil_axis`: the torsion taken as 0), the pupil of a pupil-to-glint vector (`eye_pupil_without_shift`: the glint follows the axis) and the refraction (aimed at the iris's pupil, the shift over the cornea's magnification) all have it. Without P4 the pupil is on the model's axis and it is 0, held. It is not the cornea's refraction (that is in the model, and the decentration is the same with it) and not the light's place (moved 30 mm sideways or 40 mm up or down on cal01, fitted with the shift in px: the across part does not move, the vertical part goes 6 to 18 px with kappa's vertical part taking up the rest). On the lab's three sessions (deg, left eye / right eye, nasal and above; positive h is the subject's right): cal01 +2.8, −4.4 / −3.5, −3.7; cal05 +2.2, −4.0 / −4.0, −3.9; cal09 +2.4, −4.3 / −4.5, −3.1. Nasal in both eyes, 0.18 to 0.23 mm in the left and 0.29 to 0.37 mm in the right (the literature's 0.14 to 0.18 mm in direction and about its size), the same on three days; **below** the axis by 3.1 to 4.4° (0.25 to 0.36 mm) in both where the literature has the pupil above, known to about ±1.5° and sharing its number with kappa's vertical part, the light's height and the camera's tilt: probably the detector's or the rig's. Whether the vertical part is anatomy needs other participants' sessions, whose P1 and P4 the pipeline does not yet find. The axis it is measured against is the optic axis; the line of sight against that axis is the angle the model calls kappa, alpha in the literature's words (the angle from the pupil's axis to the line of sight, kappa, is that and the decentration together): only the targets tell it. The pupil's size term is still in millimeters per millimeter of diameter.
- **Gaze, the same way every frame:** the model run backwards on the frame's P1 and P4 as two measurements, each weighted `kNoisePx` (0.1 px; the shift's prior is flat, so the level does not matter here), solved for the line of sight and the eye's shift against where it was placed, across its camera's view (mm: four numbers from four; a normal prior 10 mm
  wide on the shift, `kShiftPriorMm`, keeps it well-posed). The lights are not collimated, so a shift of the eye moves P1 and P4 by different amounts, as the model has them; P4 − P1 with a weight of 1 on P1
  holds only for a light at infinity. The shift (with its spread) is what the solve says of the head against the camera: not output yet, and nothing reads it. No P4 on a frame, no gaze (a choice made
  when the pipeline is set up, not per frame). After a grid, the model alone (the eye model's second stage only when chosen): within the grid it matches a regression on the same grid; beyond it, the optics
  extrapolate.
- **One target and by hand:** a target sets nothing in P4 (there is no zero): the lens is the grid's or, before a grid, the population's (8.5.4), and the record says what P1 and P4 leave at the target.
- **The record** keeps, per eye, under `p4`: `lens_mm` (thickness, front radius, back radius, the indices), `population_lens_mm` (the population's own, so an eye that differs shows), `residual_px` (what P1 and P4 leave at
  the targets: rms and largest) and `unreached` (a target whose image the camera does not see); in the eye's record `glint_offset_px`, whoever reads the glints; in the head model `wander`. What is left at the targets is the second
  stage's to take, visibly.
- **The slip from P1 and P4,** not the glint and the pupil (whose center drifts with its size): `oi.eye.center` gives the eye's center (`oi/eye/center`) from 1.88 P1 − 0.88 P4 (P1 − (5.7 / 6.5)(P4 − P1): in
  a typical eye P1 moves 5.7 mm × sin θ as the eye turns, P4 12.2 mm, and that mix doesn't move). This is the first-order picture (PLUGINS-SPEC 8.5.4), not the traced model the fit and the gaze run: it is not yet traced.
  `oi.head.slip` reads it, in place of the center it works out itself from the pupil and the glint; a variant
  of the slip estimator that takes it, one box for a rig with P4, waits for the glint work. [D293](../decisions/293-one-box-for-the-slip-the.md)
- **The profiles with P4** get `oi.head.fixed` (the camera is on the world). The slip's steps (`oi.eye.center` and `oi.head.slip`) are there to add, off by default. [D484](../decisions/484-dpi-slip-steps-off-by-default.md)
- **Later:** a calibration of the dynamics that estimates what isn't seen on a frame.

On the rendered P4 eyes (Le Grand's eye, the realistic synthetic rig; 2026-12-05, the numbers vary by a few hundredths of a degree from run to run, the machine loaded by other work):
- **The grid** leaves P1 0.18 to 0.19 px rms (0.37 to 0.47 at most) and P4 0.17 to 0.19 px rms (0.36 to 0.46 at most) at the targets, the lens at the eye's own 4.00 mm thick and 6.00 mm back radius (held then; the fit has its one number now), gaze 0.11° to 0.12° at the
  targets (0.17° to 0.21° at most). The basic synthetic eyes draw P4 by a rule that is not optics (P4 − P1 = 0.4 × (the pupil − the image's center) + an offset, P4 turning on 9.7 mm), and the traced model does not follow it as the paraxial one did: with the head held still
  (`rig.head_tolerance` y, z and roll at 0, which the test declares) gaze is 0.40° and 0.44° at the targets (0.76° at most; 0.26° to 0.31° before) and the point on the screen 0.6 to 1.7 mm off at 613.5 mm (2 to 3 mm before); with the head's wander
  (the rig's default tolerance, 10 mm) the point is 7 to 9 mm off. [D620](../decisions/620-p4-is-the-lights-reflection-traced-through-the-eyes-surfaces-and-the-head-wanders-between-targets.md) says what the wander costs on a still head.
- **Against a regression on the same grid,** then where the eyes look: the model alone is 0.216° at worst between the targets (within ±8°, 20 points) and 0.133° beyond them (±9°, 6 points), medians 0.097° and 0.127°, the regression 0.208° and 0.230°, medians 0.116° and 0.192°:
  as good inside, better beyond, so no correction by default. The second stage's correction was not measured on top of this fit.
- **The head drifting** 1.5 mm left and 1 mm down after a grid, with the slip steps off: 0.11° (left eye) and 0.12° (right) at (3°, −2°), against 0.05° and 0.08° before the drift (one run, the P1 and P4 solve with the shift). With the slip's steps added (one target, an average eye, measured
  before the traced model: the first-order centre) the slip (from `oi.eye.center`) was within 0.01 mm, P1's predicted place within 0.02 mm, P4's within 0.07 mm, gaze within 0.5°.
- **An eye its population does not describe** (the rendered Le Grand eyes with the Berkeley emmetropic population, whose lens has another mean; the lens held under the wander, before D622): 0.245° at worst between the targets (20 points) and 0.217° beyond, against 0.230° and 0.148° with Le Grand's own;
  P1 and P4 are left 0.17 to 0.18 px rms as with Le Grand's. The fit's cornea (7.68 mm against Le Grand's 7.79) and globe come out those of the population the eye is read through: with one light the data pin one mix of the cornea and the lens, and gaze holds.
- **On real DPI sessions** (the lab's three, one subject, 13 targets of ±3.5°; the rig as the scratch fit found it: the camera on its 379 mm arc at 29.2° elevation, the light 20 mm above it and 58 mm in front, a camera elevation 7° off the
  typed 22°; [D621](../decisions/621-the-head-is-a-slow-walk-and-the-fit-frees-what-it-had-held.md)): gaze at the targets 0.21 to 0.29° (left) and 0.26 to 0.41° (right), 0.37 to 1.01° at most, leaving one target out 0.34 to 0.73° (left) and 0.38 to 0.58° (right) (6 of the 13 targets lie
  outside the others' places, so it is scored by extrapolation and reads high); at the typed 22° (D619) cal01 left 0.85° and 1.18° leaving one target out. The fitted globes are 11.0 to 11.55 mm against the population's 11.4 ([D622](../decisions/622-the-lens-is-one-number-the-pupil-is-traced-through-the-cornea-and-sits-off-the-axis-by-an-angle-and-one-noise-rule-weighs-every-measure.md); 8.3 to 9.4 mm before it: the size is a scale of the fit, times the camera's, not a
  measurement). The camera's elevation matters much (gaze at held-out targets, scratch model, 17 sessions: 0.21° at 29.2°, 0.46° at 25.7°, 0.90° at 22.2°, 0.40° at 32.7°, 0.68° at 36.2°; about 0.07° per degree of error).
- **Not verified:** any real eye measured with P4 beyond those sessions, and any other subject (on rendered eyes the renderer draws the same surfaces the optics assumes, so the fit tracing them back is not a check of the optics; a real cornea is aspheric, the
  lens graded and tilted; a lens's decentration or tilt is not modelled); the camera's elevation and the light's place on the lab's rig (the sessions' tilt was not recorded: 29.2° is what fits); a rig with more than one light; the second stage's correction on top of this fit; the shape's fractions under the wander (held; free they ran to absurd globes on real data); readings 5° to 15° off on a machine loaded by other work (twice in the rendered comparison, 4 times in the experiment) were the test's wait, not the model (both eyes read the same wrong place, where the source's own motion had them, because the helper assumed the subject turns within 0.1 s of the latest sample); with the wait on the time the subject was shown, 9 runs of 2 grids each, 3 of them at the lowest priority, gave none (not proven by a deterministic reproduction).
- **Not built:** a nonlinear function of P1 and P4; P1's and P4's per-light stages (above); a calibration of the dynamics; the slip's center (`oi.eye.center`) from the traced model.

## 10. Open questions

1. Whether a rig with P4 wants a monocular profile (one camera, one eye).
2. The interface: drawing P4 and its search regions (see the hand-over notes for the UI session).
   *Partly answered:* steps declare their overlays
   ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)): the pupil step draws its
   outline and center, `oi.glints.blob` and `oi.p4.blob` their spots in every view.
   [D11](../decisions/011-each-plugin-provides-an-overlay-as.md)
   **[open]** Drawing the search regions (P1's square, P4's area inside the pupil): they aren't
   outputs, and a step's marks come only from its outputs.
