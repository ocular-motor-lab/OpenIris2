# OpenIris 2: dual Purkinje imaging (DPI)

**Status:** draft, 2026-11-09. Not yet checked on real DPI images (none are available yet).

**Credit.** The method is **Ryan Ressmeyer's**: the OpenIrisDPI plugin for OpenIris
(`ryan-ressmeyer/OpenIrisDPI` on GitHub, branch `master`, commit `71785d4`; Horwitz lab, University
of Washington, and Yates lab, UC Berkeley), described in

> Ressmeyer, R. A., et al. "OpenIrisDPI: An open-source digital dual Purkinje image eye tracker for
> visual neuroscience." *Journal of Neuroscience Methods* (2026): 110693.

The stages here are a **new implementation** in OpenIris 2's style, written from a reading of that
plugin's code and its wiki (*Algorithm and Parameters*). No code was copied.

## 1. What DPI measures

A light on the eye makes four reflections, the **Purkinje images**: P1 from the front of the
cornea, P2 from its back, P3 and P4 from the front and back of the lens. P1 is the bright corneal
reflection every infrared tracker sees (the "glint"). P4 is about 100 times dimmer, a little smaller,
and is seen through the pupil. When the eye **translates**, P1 and P4 move together; when it
**rotates**, they move by different amounts. So **P4 − P1** measures eye rotation while ignoring
small head or camera movement. That is what makes DPI precise (Ryan reports sub-arcminute precision
at 500 Hz).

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

Ryan's plugin is one function. Here it becomes four steps of the profile's eye pipeline, two the
plugin's (P1 and P4) and two the core's (the rough center and the pupil)
([PLUGINS-SPEC 18](PLUGINS-SPEC.md#18-steps-and-connections)), each connected to the
others by what it reads, and each replaceable on its own
([PLUGINS-SPEC 2](PLUGINS-SPEC.md#2-one-rule-inputs-and-outputs)). P1's and P4's are the `dpi`
plugin ([plugins/dpi](../../plugins/dpi/README.md)), a module loaded at start-up like the others
([PLUGINS-SPEC 17](PLUGINS-SPEC.md#17-loading-plugins)). It needs nothing beyond the core, where
the pupil and glint thresholds it shares with the core's stages stay. The steps, in the order
they run:

| Step | Ryan's step | Requires (can use) | Provides |
|---|---|---|---|
| `pupil.centroid.approx` (the core's) | 2. rough center | — | `oi/pupil_approx/center`, `oi/pupil_approx/size` |
| **`glints.p1`** | 4. P1 | (`oi/pupil_approx/center`) | **`dpi/p1`**, **`dpi/p1_predicted`**, `oi/glints` (P1, labeled) |
| `pupil.centroid` (the core's) | 3. pupil fit | (`oi/pupil_approx/center`, `oi/pupil_approx/size`) | `oi/pupil/center`, `oi/pupil/size`, `oi/pupil/ellipse`, `oi/pupil/contour` |
| **`dpi.p4`** | 5. P4 | `dpi/p1`, `oi/pupil/center`, `oi/pupil/size` (`oi/pupil/ellipse`) | **`dpi/p4`**, **`dpi/p4_predicted`**, **`dpi/p4_p1`** |

- **The rough center** is the existing first-pass stage: the same idea (centroid of dark pixels on
  a coarse grid), and it shares the pupil threshold.
- **P1 is a glint,** found before the refined pupil (neither reads the other, so the profile's
  order decides). It searches around where the rig's light puts it, or around the rough pupil
  center instead of the fitted one (7). It also writes P1 as an ordinary glint
  (`oi/glints`, one item, labeled `P1`), so everything that knows glints works with no
  change: the app draws it, and a pupil-to-glint calibration can use it.
- **The pupil** is the core's pupil step (2026-11-17; it was Ryan's convex-hull method as a step of
  its own, `pupil.hull`). The core's took his idea: the pupil is convex, so a ray to its edge that
  stops well inside the convex hull of the others met a reflection over the pupil, and that edge
  counts as unseen; it also passes a glint inside the pupil (P1 often is) and gives the ellipse
  from its area's moments, as his Moments fit did. On the rendered eyes it was 4 to 20 times
  closer to the true center than the hull of the dark pixels in a search circle, which any dark
  pixel in the circle widens (7).
- **P4 comes last,** because it reads both the pupil (where to look) and P1 (what to ignore): its
  connections put it after them. It reads the pupil through its outputs, so it works with any pupil
  step it's connected to: with an ellipse it uses the ellipse, otherwise a circle of the pupil's
  diameter.
- **The DPI signal,** P4 − P1, is its own small output, so the Monitor can plot it and remote
  clients can take it by ID without computing it.

Each stage smooths only the part of the image it reads. A shared blurred image waits for image
outputs ([PLUGINS-SPEC 3.2](PLUGINS-SPEC.md#32-images)).

## 4. The `dpi/` outputs

Definitions in [plugins/dpi/outputs/dpi/](../../plugins/dpi/outputs/dpi/), generated with the
plugin (`dpi/outputs.hpp`: `oi::out::dpi::P1`, `P4` and `P4P1`) and registered when its module
loads; recordings and calibration records carry them, so they read without the plugin
([PLUGINS-SPEC 18.10](PLUGINS-SPEC.md#1810-output-definitions-load-with-their-module)). All per
view, in image pixels. `gaze.dpi` gives the eye model's own model, `oi/model/eye` (9).

| ID | Fields | Status |
|---|---|---|
| `dpi/p1` | `p1` (point, px), `size` (px) | `good`; `failed` when no spot is big enough, or none is near where the light puts it |
| `dpi/p1_predicted` | `position` (point, px): where the rig's light puts P1, where it's searched (7) | `good`; `not_measured` without lights in the rig or a rough pupil center, or with `search` = `pupil` or `anywhere`; `failed` when the light doesn't face the cornea (beyond the cornea's cap) |
| `dpi/p4` | `p4` (point, px), `size` (px) | `good`; `failed` when no spot, or P1 missing; the pupil's status (`no_pupil`…) without a pupil |
| `dpi/p4_predicted` | `position` (point, px): where P1 and the pupil put P4, where it's searched (7) | `good`; `not_measured` without P1 or a pupil |
| `dpi/p4_p1` | `p4_p1` (point, px): P4 minus P1 | `good` when both are; else the first one's problem |

- **Position:** the centroid of the spot's brightness above the background level (P1's threshold
  for P1, the pupil threshold for P4), sub-pixel. Image coordinates, pixel centers at integers
  ([SPEC 9.1](SPEC.md)).
- **Size:** the diameter of the disk with the area of the spot's moment ellipse,
  √(major × minor), where each axis is 4 √λ of the brightness-weighted second moments. For a
  uniform disk this is its diameter; for a Gaussian spot of width σ, 4σ.
- Recording columns: `left_dpi_p1_x`, `left_dpi_p1_size`, `left_dpi_p4_x`, `left_dpi_p4_p1_x`…
- Ryan's spot angle and elongation are not kept (nothing used them); a later facet can add them.

## 5. Settings

In pixels, like the other built-in stages for now (PLUGINS-SPEC 10 asks for mm; that waits for
every view's scale). **Subject** settings are per eye and shown in the Eyes tab; the rest are advanced.

| Setting | Ryan's | Default | Role | Used by |
|---|---|---|---|---|
| `pipeline.pupil.threshold` | PupilThreshold | 60 (profile: 30) | subject | approx, `pupil.centroid`, `dpi.p4` (P4's background) |
| `pipeline.glints.threshold` | P1Threshold | 230 (profile: 245) | subject | `glints.p1` (shared with `glints.blob`) |
| `pipeline.dpi.blur` | BlurRadius | 2 px | advanced | all three |
| `pipeline.glints.p1.roi_radius` | P1RoiRadius | 40 px | subject | `glints.p1`: where P1 is measured, labeled *P1 measuring radius* (the search is another setting: *P1 search radius*) |
| `pipeline.glints.p1.min_diameter` | P1MinDiameter | 5 px | subject | `glints.p1`: with `max_diameter`, one range, *P1 size* |
| `pipeline.glints.p1.max_diameter` | (new) | 40 px | subject | `glints.p1`: a wider region or spot isn't P1 (7) |
| `pipeline.glints.p1.search` | (new; was `rough`) | model | advanced | `glints.p1`: where P1 is looked for: around where the light puts it (`model`), around the pupil, or anywhere: the core's glint search, the same as `glints.blob`'s (7) |
| `pipeline.glints.p1.search_radius` | PupilSearchRadius (was 200 px, and 100 px with `lights`) | 3 mm (synthetic profile: 5.5; realistic: 3) | subject, per eye | `glints.p1`: how far from where the light puts P1, or from the pupil, P1 is looked for, in mm at the eye; the same setting as `glints.blob`'s and `dpi.p4`'s, with a circle in the Eyes tab (7) |
| `pipeline.glints.p1.pick` | (new; was what `rough` also said) | nearest (synthetic profile: largest) | advanced | `glints.p1`: which bright region is P1: nearest the search's center, the largest, or the centroid of all (Ryan's) (7) |
| `pipeline.dpi.p4.roi_radius` | P4RoiRadius | 15 px | subject | `dpi.p4`: where P4 is measured, labeled *P4 measuring radius* |
| `pipeline.dpi.p4.min_diameter` | P4MinDiameter | 0.5 px | advanced | `dpi.p4` |
| `pipeline.dpi.p4.max_diameter` | (new) | 0 (none) | advanced | `dpi.p4`: a wider spot (P3) isn't P4 (7) |
| `pipeline.dpi.p4.edge_margin` | PupilMaskErodeRadius | 3 px | advanced | `dpi.p4` |
| `pipeline.dpi.p4.p1_exclusion` | (P1RoiRadius) | 40 px | advanced | `dpi.p4` |
| `pipeline.dpi.p4.search` | (new; 2026-11-25) | model (synthetic profile: anywhere) | advanced | `dpi.p4`: where P4 is looked for, the core's search as P1's: around where P1 and the pupil put it (`model`), around the pupil, or anywhere in the pupil (7) |
| `pipeline.dpi.p4.search_radius` | (new; was 40 px, 0 = anywhere, per eye) | 1.5 mm | subject, per eye | `dpi.p4`: P4 is searched this close to where P1 and the pupil put it (or to the pupil), in mm at the eye; the same setting as P1's (7) |

Shared paths are one setting: the pupil threshold the user tunes for the pupil is also P4's
background level, as in Ryan's plugin. Five of the subject settings are the five sliders of Ryan's
quick settings; the others are P1's size range (2026-11-17), for cameras that see the lids, where
the light saturates the skin, and P1's and P4's search radii around where they should be, each
drawn around its place on the Eyes tab while it's set.

## 6. Its profiles

In [plugins/dpi/profiles/](../../plugins/dpi/profiles/), one file each: they go in the plugin's
module and are listed with the built-in profiles while it's on
([PLUGINS-SPEC 22.4](PLUGINS-SPEC.md#224-profiles-from-plugins)).

**"DPI binocular rig"**, for a real rig:

- **Source:** Teledyne cameras (Spinnaker), 500 Hz, one camera per eye (Ryan's "Spinnaker Dual
  Camera"). Which camera is which eye: `source.spinnaker.camera0.serial` and `camera1.serial`
  (empty: the order Spinnaker lists them); set them and save the profile under your own name.
- **Pipeline:** `head.fixed` before the eyes; `pupil.centroid.approx` → `glints.p1` → `pupil.centroid` →
  `dpi.p4`. The slip's steps (`dpi.center`, `head.slip`, the slip estimator) are there to add, off by default.
- **Settings:** Ryan's defaults (pupil threshold 30, P1 threshold 245, the rest as in 5).
- **Calibration:** `gaze.dpi`: the 3D eye model with P1 and P4 (9), 9 targets at ±8°; no correction
  unless chosen (PLUGINS-SPEC 8.5).
- **Monitor:** P4 − P1 (`dpi/p4_p1`) and the pupil.

**"Synthetic DPI rig (basic)"**, to try the pipeline without a rig: the synthetic eyes with P4 turned on
(`source.synthetic.p4`), at 500 Hz. The synthetic eye's glint is P1; P4 is a dim spot near the
pupil's center that moves almost as much as the pupil, while P1 moves half as much, so P4 − P1
follows the eye's rotation (the synthetic eyes don't shift). The eyes are small (pupil radius 28 px, spots
about 3 px across, 25 px apart), so the profile sets smaller values than Ryan's: search radius
80 px, smoothing 1 px, P1 threshold 200 and minimum 1 px, P1 square 8 px, P4 square 6 px, P1
exclusion 8 px. Same pipeline, calibration, Monitor and Eyes tab as the rig's. P4 is off in the other synthetic
profiles (ordinary infrared trackers rarely see it), so their results don't change.

**"Synthetic DPI rig (realistic)"**, with exact ground truth: the core's rendered eyes' DPI setup (ray-traced
eyes, a camera straight ahead at about 39 px/mm, one LED), so P1 to P4 come from the cornea and the
lens as in a real eye, and the eyes look at calibration targets. 100 Hz on a 432 × 336 region
per eye, which holds the pupil (about 190 px across) wherever it moves, at ±8° too.
At the renderer's default exposure (0.8 ms) P3 and P4 saturate in their centers, which Ryan's
method doesn't expect, so the profile halves it (0.4 ms): only P1 saturates, P4 peaks at about
150 gray levels, the iris is about 55 and the pupil about 10 (pupil threshold 30, Ryan's default).
Search radius 110 px (P1's, without the light). P3 stays as
bright as P4 and wanders across the pupil with the gaze, closer to P1 than P4 on some frames and
farther on others, so no P1 exclusion separates them; it's wider than P4 (about 10 px against 5), so P4's maximum
width (7 px) sets it aside, and the exclusion (20 px) only covers P1 and P2. Calibration:
`gaze.dpi`, as the rig's.

## 7. Differences from Ryan's plugin

Carried over: the whole method of 2, with Moments as the pupil fit, his defaults, and his rule that
P4 needs P1.

Changed, on purpose:

- **Split into stages** (3), each reading the others through outputs.
- **P1 is searched where the rig's light puts it** (`pipeline.glints.p1.search` = `model`, the
  default, was `rough` = `lights`; 2026-11-17), not around the pupil. The search is the core's, the same as `glints.blob`'s (2026-11-25, `glint_search.hpp`, PLUGINS-SPEC 8.5.3): the model's prediction, with the cornea's cap deciding whether there is one, and a search size in millimeters at the eye, `pipeline.glints.p1.search_radius` (3 mm; was 100 px around the prediction and 200 px around the pupil), turned into pixels by the globe's scale; which region is P1 is `pipeline.glints.p1.pick` (nearest, the old `lights`; largest; all, Ryan's). When the rig gives the lights (the rendered eyes'
  source does; a real rig once they're entered in Rig), the light nearest the eye (P1 is its
  reflection; the eye's center step takes the same one) puts P1 where its reflection on the cornea
  shows, by the law of reflection, on the eye in 3D whose pupil shows at the rough pupil center
  (`eye_glint`, PLUGINS-SPEC 8.5.3; 2026-11-20). The eye, its camera and the light are where the
  eye's globe is (`GlobeOf::eye_now`, PLUGINS-SPEC 8.12 part 4): the eye model's when a calibration
  found the eye, by hand included; before one, the default eye model (a typical eye where the rig
  says eyes usually are), never the rig's eye on its own; without the camera's pose, no place (as
  `largest`); a rough center beyond the eye's pupil sphere, none either. The globe is where the head is this frame
  (the setup's head step, `head.fixed` or `head.sensor`) moved by the slip predicted for it
  (`head.slip`), when the profile has those steps; else where the calibration found the head. The
  search circle is `pipeline.glints.p1.search_radius` (mm) around that place, and P1 is the
  bright region reaching into it nearest the place, of those with at least a quarter of the most
  light there; none there, P1 isn't found. The place is its own output, `dpi/p1_predicted`, kept
  when P1 isn't found: the app draws it as a faint cross, and the search radius's circle around it
  while the radius is set. No lights in the rig: as `largest`, around the rough pupil center
  (`pipeline.dpi.search_radius`, as Ryan's). On the rendered goggles the place is within 0.3 mm of
  the true P1, and P1 is found on every frame at the default P1 size (5–40 px), where the largest
  region at that size is a patch of lit skin on a quarter of them. The synthetic profile keeps
  `largest`: its eyes are drawn, not traced, so their P1 follows no light. A rig that doesn't match
  the images (lights or a camera entered wrong) shows as "P1 not found", away from the cross.
- **P1's rough position can be in the largest bright region** (`largest`), not the centroid of
  every bright pixel (`all`, Ryan's rule, still a choice). Any
  other reflection above the P1 threshold (a saturated P4, a second light) pulls Ryan's centroid
  away from P1, and the square where P1 is measured then misses it or cuts it (a synthetic eye
  with a saturated P4 and a 15 px square shows it). P1 is the largest reflection unless another
  saturates over a larger area: then nothing tells them apart by brightness, and the image should
  be darker (as on a real rig, where only P1 saturates).
- **The pupil is the core's** (`pupil.centroid`, 2026-11-17), with his idea in it: the convex
  hull, here of the rays' ends, sets aside a ray stopped by a reflection over the pupil (more than
  1 px, or 3 % of the radius, inside the hull of the others), and the edge behind it is unseen. The
  rays start inside what's seen of the pupil and stop at its edge, so a dark patch beyond it can't
  widen the pupil the way it widens a hull of every dark pixel in a circle; each pixel of a thin
  band at the edge counts by its gray level (sub-pixel), and the ellipse comes from the area's
  moments, as his Moments fit. Its quality is the share of the rays that see the edge. Ryan's had
  none.
- **Second moments** use the standard eigenvalues; Ryan's formula drops a factor of 4 on the cross
  term, which only matters for tilted, elongated spots.
- **P1 has a size range** (`pipeline.glints.p1.min_diameter` and `max_diameter`, per eye, one
  range on the Eyes tab: *P1 size*; 2026-11-17). Ryan's has only the smallest. On a camera that sees
  the lids (the goggles of the rendered eyes; phone videos), the light saturates the skin below the
  lower lid and patches of the sclera, the largest bright regions near the pupil, and P1 was taken
  there. A bright region wider than the largest P1 isn't P1; the measured spot must be within the
  range too. The regions are seen whole: blocks one block apart join (a lash across the lit skin
  doesn't cut it into pieces as small as P1), and the bright blocks beyond the search circle count
  (a region it cuts isn't judged by its part inside); only regions reaching into the circle can be
  P1. The default largest (40 px) is P1's window. Without the rig's lights, set it for the camera:
  on the rendered goggles P1 is about 10 px across and lit patches of skin and sclera up to 30, so
  20 px finds P1 on every frame (40 px misses some, no limit nearly all); with them, 40 px does.
- **P1 is the region with the most light** above the threshold (with `rough` = `largest`), not
  the most bright blocks: P1 saturates, where a lit fleck of skin or iris barely
  passes the threshold (on the rendered goggles, a fleck by the lower lid had more blocks than P1
  and a fifth of its light).
- **P1 is measured on its own pixels:** in the square, only those of its region's blocks and of the
  blocks touching them (its rim, where blocks fall below the threshold but pixels don't). Ryan's
  measures everything bright in the square, which assumes P1 is alone there; with the lids and the
  sclera in view, lit flecks in the square made P1 wider than it is. With `rough` = `all`, all the
  regions that can be P1 are measured, as his.
- **P4's mask** is the pupil ellipse shrunk by the edge margin, not the eroded hull polygon (the
  stage reads only outputs); P1 is excluded as a disk of `p1_exclusion` around P1, not a square.
- **P4 must lie inside the pupil** (2026-11-17). Its spot, the pixels of the smoothed image above
  the background connected to its brightest pixel (P1's disk left out), must not reach outside the
  pupil at all: one that does is the iris at the pupil's edge or a reflection half on the iris (P1
  on the pupil's edge, when P1 was found elsewhere), and was taken for P4 over the iris. It's set
  aside, all of it, and the next brightest tried. Ryan's edge margin alone doesn't do this: a
  reflection on the edge shows inside the margin. On the smoothed image, a set-aside spot takes
  its halo with it (on the image as it is, the halo stayed and was measured as P4); the price is
  that a P4 within about the smoothing of the edge joins it and is left out, where the edge margin
  would cut it anyway.
- **P4 is searched where it should be** (`pipeline.dpi.p4.search_radius`, 1.5 mm; 40 px until 2026-11-25, when P4 got P1's search: `search` model, pupil or anywhere, the size in mm; 2026-11-17), not
  anywhere in the pupil: P4 is dim, and anything brighter in the pupil was taken for it. In a
  typical eye (Le Grand's, as the rendered eyes trace it), P4 − P1 turns on a sphere of 6.4 mm as
  the pupil turns on its own 10.4 mm (`gaze.dpi`'s average eye, PLUGINS-SPEC 8.8), and moves 1.76
  times P1's offset from where the cornea's center shows, the other way: P1 says where the light
  is, so the place (`dpi::p4_predicted`) needs from the rig only where the eye's center of rotation
  shows. The 6.4 mm and the 1.76 are worked out from the subject's eye's cornea and lens (`EyePopulation::purkinje`, PLUGINS-SPEC 8.5.4; they were fitted on the rendered goggles over every light layout: 6.5 and 1.73, and the optics gives them within 2 %) (one LED, two, a ring,
  one at the camera), gaze over ±20° × ±15°, and holds on the DPI camera too. The center is where
  the eye's globe shows (`globe_in_view`, as for P1); an error there moves the place only 0.16
  times as much. Only P4's brightest pixel must be in the circle; P4 is measured on the pupil's
  pixels around it, so one near the circle's edge isn't cut, and it must still lie inside the
  pupil. The place is its own output, `dpi/p4_predicted`, drawn as a faint cross, and the radius's
  circle around it while it's set. 0: anywhere in the pupil, as Ryan's (the basic synthetic profile:
  its eyes are drawn by their own rule, not traced).
- **No pupil, no P4:** with no pupil found, P4 takes the pupil's status (`no_pupil`…). Ryan's
  searched the whole circle instead.
- **No pupil, P1 anyway:** without a rough pupil center, P1 is searched in the whole eye region.
- **P4 can have a maximum width** (`pipeline.dpi.p4.max_diameter`, 0 by default: none, as
  Ryan's). Ryan's P4 is the brightest pixel in the pupil, and his wiki warns that anything brighter
  is taken for P4. P3, the reflection from the front of the lens, is larger than P4: with a maximum
  width, a brightest spot wider than it is set aside and the next brightest tried (up to eight
  tries in all, with those reaching outside the pupil). On the rendered eyes, where P3 is as bright as P4, this is what makes P4 reliable.
- **Smoothing:** a binomial kernel of the same width (radius 2: [1 4 6 4 1]/16, σ = 1 px against
  OpenCV's 1.1 px), with no OpenCV needed. P1's rough search uses block averages of the smoothed
  image, as his downsampling does: without the smoothing, one noisy pixel at the threshold pulled the
  rough position off P1 on the synthetic eyes.

Not carried over:

- **`EllipseFit`** (fitting an ellipse to the hull's points). Moments was his default and the more
  stable; an ellipse fit to the seen edge (which would also see past a lid) can come later.
- **`DsFactor`** (trading precision for speed by downsampling). The stages here run at full
  resolution, except P1's coarse search (2 × 2 blocks at the default radius).
- **Debug images** (the overview, pupil, P1 and P4 views). They wait for debug image outputs
  ([PLUGINS-SPEC 3.2](PLUGINS-SPEC.md#32-images)).
- **The `Cropping` setting:** OpenIris 2's eye regions and camera ROI do this.
- **The UDP client** (Python): OpenIris 2's remote clients take `dpi/…` outputs by ID.
- **The IR safety script** in the repository: about the illuminator, not tracking.

## 8. What needs real DPI data

Tested only on synthetic images (`plugins/dpi/tests/test_dpi.cpp`): an elliptical pupil (210 × 190 px) with an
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
Through the tracker (the stages reading the rig the rendered source gives, the whole 640 × 480
image, before any calibration: the default eye model): P1 within 0.65 px, its place within
0.25 mm; P4 within 0.1 px, its place within 0.03 mm. On the DPI camera, fixed to the world, through
the tracker with its profile and the eyes looking around: P1's place within 0.03 mm, P4's within
0.09 mm (before the default eye model, the eye taken to face the camera put P1's about 2 mm off).
With the eye model calibrated by one target, `head.fixed` and `head.slip` (with `dpi.center`), the head
drifting 1.5 mm left and 1 mm down after it: the slip within 0.01 mm, P1's place within 0.02 mm and
P4's within 0.07 mm (without the slip step, 0.80 and 0.31 mm off).
Where P1, the pupil and the globe put P4, over 1,088 reflections (the goggles' four light layouts
and the DPI camera, both eyes, gaze over ±20° × ±15°): within 0.20 mm of the truth.

To check on a real rig:

1. **Defaults:** thresholds, ROI radii and the 40 px P1 exclusion on real images, at both
   magnifications (Ryan's olDPI and ohDPI).
2. **P4 precision** against Ryan's plugin on the same video: the same frames through both, P4 − P1
   compared sample by sample. The core's pupil and the ellipse mask should change the pupil a
   little and P4 not at all.
3. **Speed** at 500 Hz with real image sizes. On a synthetic 480 × 400 eye image (a pupil about
   200 px across) with the default 200 px search radius, the four steps take 1.1 ms per eye image
   with the core's pupil (2026-11-17; `pupil.hull` took 1.3 to 1.9 ms in the same runs, on the
   development Mac, which was busy; `openiris_tests "[.timing]"`). At 500 Hz two eyes have 2 ms.
   Not profiled yet.
4. **Failure cases:** P4 near the pupil edge (now set aside when its spot reaches outside it, 7),
   P1 crossing the pupil edge, eyelashes in the search
   circle, P1 and P4 overlapping (looking along the illuminator's axis).
5. **Calibration:** the three DPI profiles use `gaze.dpi`, this plugin's calibration: the 3D eye
   model with P1 and P4 (9; first a regression on P1 and P4 as two points, PLUGINS-SPEC 8.6). Real
   data will tell whether the linear correction is enough and how far P4 stays visible. Ryan's
   calibrates outside the tracker.
6. **P4's maximum width** on real images, where P3 is large and dim; and whether a rig needs it.

## 9. Gaze from the eye model (draft, 2026-11-17)

The PI: "can we do a model based dpi calibration? maybe too many parameters? Can we fix some and
fit it in a way that for the calibrated range gives the same result as the regression?" Then: "I
just dont want to have the issue again that we add something like the manual model and that is not
in the DPI one", "would rather keep the pupil cr calibration neat", "keep p1 and p4 separate as
inputs always, in case our fit ends up giving them different weights, or a nonlinear function", and
"I don't think for now we want to make decisions each frame". *Not built.*

- **`gaze.dpi` is the 3D eye model with a signal of its own.** The core's eye model
  (`gaze.eye_model`, the pupil and pupil-CR calibration) stays as it is and gains a hook: a signal
  a plugin adds (its inputs, its fit, gaze from it; `EyeModelSignal`, PLUGINS-SPEC 8.8.2).
  `gaze.dpi` is the eye model with the DPI signal, so it has everything the eye model has and will
  have: placing by hand, one target, the grid and its correction, the globe, the head and the slip.
  P1 and P4 stay the plugin's.
- **The pupil stays required:** it places the globe (its place and scale) and kappa, as in every
  eye model. The DPI signal fits only its own part on top.
- **P1 and P4, two inputs:** P4 = zero + R × (the eye's turn as the camera sees it) + w × P1, per eye.
  The eye's turn comes from the globe: the camera's direction and roll seen from it, kappa, the
  pixel size. Fitted: the zero (2), R (1; the subject's eye's, from its cornea and lens, to start: 6.4 mm for Le Grand's) and w (1; 1 to start). On a
  grid, a linear least squares, w held near 1 (P1 and P4 moving together isn't gaze, as the
  regression's rule says); with one target or by hand, the zero alone. A different weight, or a
  nonlinear function later, changes the fit, not the inputs.
- **Gaze, the same way every frame:** from P1 and P4 when the pipeline has them (a choice made when
  the pipeline is set up, not per frame); no P4 on a frame, no gaze. After a grid, the model alone
  (the eye model's correction on the signal's residuals only when chosen): within the grid it
  matches the regression; beyond it, the sphere extrapolates.
- **The slip from P1 and P4,** not the glint and the pupil (whose center drifts with its size): a dpi
  step gives the eye's center (`oi/eye/center`) from 1.88 P1 − 0.88 P4 (P1 − (5.7 / 6.5)(P4 − P1): in
  a typical eye P1 moves 5.7 mm × sin θ as the eye turns, P4 12.2 mm, and that mix doesn't move).
  `head.slip` reads it in place of the center it works out itself from the pupil and the glint (2026-11-26: the core's
  `eye.center` step is gone; a DPI variant of the slip estimator, one box for a DPI rig, waits for the glint work).
- **The DPI profiles** get `head.fixed` (the DPI camera is on the world). The slip's steps (the dpi
  eye-center step and `head.slip`) are there to add, off by default (the PI: "keep slip disabled by
  default. I want to add the machinery for it … Most tests should go without it").
- **The regression goes** once, on the rendered eyes, the model matches it within ±8° on left-out
  targets and between them; the comparison reports both beyond the grid too.
- **Later, the PI's:** a calibration of the dynamics that estimates what isn't seen on a frame.

**As built (2026-11-17).** The eye model's hook (`EyeModelSignal`: declare, read, fit, gaze, and
center for `center_seen_px`), `gaze.dpi` on it, `dpi.center` and the profiles (the eye model's
correction, which the profiles chose linear, deleted 2026-11-21).
On the rendered DPI eyes:
- **The grid** fits P4's sphere at 6.1 mm (Le Grand's 6.5) and P1's weight at 1.07 to 1.08: the
  data does weigh P1 a little apart from P4. 0.13° from the model alone at the targets, 0.06° to
  0.07° with the correction. On the basic synthetic eyes 4.16 mm (their drawing's rule) and 1.004.
- **Against the regression it replaced,** the same grid, then where the eyes look: between the
  targets (within ±8°) 0.22° at worst for both, 0.12° and 0.11° medians; beyond them (±9°) 0.21°
  against 0.24°. With a quadratic correction the model was 0.27° at worst between the targets and
  0.14° beyond: the linear one matches the regression inside, as the PI asked. Measured again
  2026-11-21: the model alone 0.22° at worst between the targets and 0.21° beyond, with the linear
  correction 0.21° and 0.23°, the regression 0.23° and 0.26°: the model alone matches the
  regression inside and does best beyond, so no correction by default.
- **The head drifting** 1.5 mm left and 1 mm down after one target, with the slip's steps added: the
  slip (from `dpi.center`) within 0.01 mm, P1's predicted place within 0.02 mm, P4's within 0.07 mm,
  gaze within 0.5° (one target, an average eye).
- **Not built:** P1's weight's prior as a setting; a nonlinear function of P1 and P4; the PI's
  calibration of the dynamics.

## 10. Open questions

1. Whether `dpi/p1` should exist at all, given P1 is also written as a glint labeled `P1`
   (`oi/glints`). Kept for now: DPI consumers get a pair of facets with the same fields, and
   recordings get clear columns.
2. Whether a DPI rig wants a monocular profile (one camera, one eye).
3. The interface: drawing P4 and its search regions (see the hand-over notes for the UI session).
   *Partly answered* (2026-11-14, steps declare their overlays,
   [PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)): the pupil step draws its
   outline and center, `glints.p1` and `dpi.p4` their spots, labelled P1 and P4, in every view.
   **[open]** Drawing the search regions (P1's square, P4's area inside the pupil): they aren't
   outputs, and a step's marks come only from its outputs.
