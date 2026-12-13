# OpenIris 2: rendered eyes (a ray-traced synthetic eye)

**Status:** the source `oi.cameras.rendered`, tested, in the core beside the basic synthetic eyes (`src/core`:
`openiris/rendered_eye.hpp`, `tests/test_rendered_eye.cpp`; its profiles in `src/core/profiles`,
PLUGINS-SPEC 21.2). Its defaults: Le Grand's eye, goggles with a hot mirror as the camera, one LED
below and temporal as the light, a realistic iris for torsion, eyelids and eyelashes, and presets
for other cameras and lights. **The source draws the rig's cameras and lights**
([6.2](#62-the-rigs-cameras-and-lights), PLUGINS-SPEC 8.15): the presets below are what the tools
and the tests draw with, and what the built-in profiles' rig values were made from.
[D453](../decisions/453-rendered-eyes-ray-traced-le-grands-eye.md), [D154](../decisions/154-rendered-eyes-in-the-core.md)

The synthetic eyes ([SPEC 20](SPEC.md#20-testing), `oi.cameras.synthetic`) are flat drawings: a pupil,
an iris and a sclera at fixed gray levels, and a glint placed by a formula. They are fast (1000 Hz
and more) and right for testing the pipeline and its speed, but they have no optics: the pupil
isn't seen through a cornea, and the glint isn't a reflection.

The **rendered eyes** are a physical eye model, a camera and infrared lights, ray traced on the
CPU. What they give that the synthetic eyes can't:

- the pupil **as the camera really sees it**, through the cornea: displaced, magnified and
  distorted by refraction, so a test can say how much that matters;
- **true Purkinje images** P1 to P4 of every light, with their exact positions;
- a textured iris that turns with the eye, so **torsion** can be measured and checked;
- eyelids and eyelashes that hide parts of the pupil and iris, as real ones do;
- exact ground truth for all of it, per frame.

It is not a game engine: a few analytic surfaces, a pinhole camera and a
short ray tree per pixel, in one C++ file (`src/core/sources/rendered_eye.cpp`).

![Rendered eyes](../images/rendered-eyes.png)

*Top: goggles with one LED (the default); a headset camera from below with two LEDs; a desk camera
with a ring of four. Bottom: the DPI setup (P1 at lower right, P4 at upper left, in the pupil); a
coaxial LED (bright pupil); a close-up with the truth drawn on it: the pupil's center through the
cornea (blue) and without it (cyan), P1 (red, on the saturated spot), P4 (green), the lid margins
at the pupil's column (yellow).*

## Contents

1. [Frames and units](#1-frames-and-units)
2. [The eye](#2-the-eye)
3. [Iris](#3-iris)
4. [Eyelids and eyelashes](#4-eyelids-and-eyelashes)
5. [Lights](#5-lights)
6. [Camera](#6-camera)
7. [Eye movements](#7-eye-movements)
8. [Rendering](#8-rendering)
9. [Ground truth](#9-ground-truth)
10. [The source and its settings](#10-the-source-and-its-settings)
11. [Tests and what they measured](#11-tests-and-what-they-measured)
12. [The simple model](#12-the-simple-model)
13. [Simplifications and what could come next](#13-simplifications-and-what-could-come-next)

## 1. Frames and units

Millimeters and degrees. Each camera sees one eye (camera 0 the left eye, camera 1 the right, like
the synthetic source), and each eye is rendered in its own frame:

- **Head frame, centered on the eye** (H): the head frame of [SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data)
  (x forward, y to the subject's right, z down) with its origin at that eye's **center of rotation**.
  The camera, the lights and the eyelids are fixed in it.
- **Eye frame** (E): turns with the eye. Its x axis is the **line of sight**. The eye's
  orientation is the rotation H ← E, from Fick angles (h, v, torsion) with the subject's signs
  ([SPEC 9.3](SPEC.md#93-rotations)): R = Rz(h) · Ry(v) · Rx(torsion), the same convention as
  `fick_quaternion()` in `eye_model.hpp`.
- **Optical frame** (O): also turns with the eye; its x axis is the eye's **optical axis**, the
  axis of the cornea, lens and pupil. It differs from E by kappa ([7](#7-eye-movements)):
  R_EO = Rz(−κh) · Ry(−κv) (the optical axis is kappa temporal of the line of sight). The optics are built along the x axis of O, which keeps every surface a
  conic of revolution about that axis (a sphere, an ellipsoid, a paraboloid, a hyperboloid) or a plane across it.

## 2. The eye

**Le Grand's full theoretical eye** (relaxed), the schematic eye behind `EyeShape`'s defaults in
`eye_model.hpp` (cornea 7.8 mm, its center 5.7 mm in front of the center of rotation, the entrance
pupil 10.4 mm in front of it). The **center of rotation is 13.5 mm behind the corneal apex**. In the
optical frame (x along the optical axis, origin at the center of rotation):

| Surface | Vertex x (mm) | Radius at the vertex (mm) | Center x of that sphere (mm) | Conic constant Q | Index after it |
|---|---|---|---|---|---|
| Anterior cornea | 13.50 | 7.8 | 5.70 | −0.26 | 1.3771 (cornea) |
| Posterior cornea | 12.95 | 6.5 | 6.45 | 0 | 1.3374 (aqueous) |
| Iris and pupil (a plane) | 9.90 | — | — | — | — |
| Anterior lens | 9.90 | 10.2 | −0.30 | −3.13 | 1.42 (lens) |
| Posterior lens | 5.90 | −6.0 | 11.90 | −1.0 | 1.336 (vitreous) |

**The surfaces are conics.** A surface of vertex `v` and radius `R` at it is, with `ρ` the distance from the axis and `w = v − x`, `ρ² + (1 + Q) w² − 2 R w = 0`: Q = 0 a sphere, between −1 and 0 a
prolate ellipsoid (the cornea flattens away from its apex), −1 a paraboloid, below −1 a hyperboloid. The constants are the human eye's in Navarro's schematic eye (the cornea's −0.26, the lens's
−3.13 and −1.0) and are **constants of the model, not fitted numbers**: every eye the model draws, predicts or fits has them (what a species' cornea and lens are is not known here), and
they are `EyeSurfaces`' defaults (an eye of spheres, Le Grand's as it was drawn, sets them to 0). The radii and the numbers above are the vertices'; the limbus's plane, the sclera's sphere and the globe's radius are
worked out with the vertex's sphere. The cornea ends where its conic is as wide as the iris (5.85 mm from the axis, the limbus's ring), which is 0.15 mm in front of the plane where the sclera's sphere meets the sphere's ring: a step that small. [D619](../decisions/619-the-corneas-and-the-lenss-surfaces-are-conics-with-the-human-eyes-constants-none-of-them-fitted.md)

- **Cornea:** the cap of the anterior conic out to the **limbus**, 5.85 mm from the axis (an iris
  11.7 mm wide, white to white, the typical width by default), at x = 10.86 mm.
- **Sclera:** a sphere of 12.335 mm around the center of rotation, the one that meets the cornea at
  the limbus. Diffuse and white in infrared, with a faint texture, and wet: it reflects the lights
  too (a scleral glint, not a Purkinje image) when the geometry puts one there.
- **Pupil:** a hole in the iris plane, at the anterior lens's vertex (Le Grand's aperture stop),
  a circle centered on the optical axis. Its diameter changes over time ([7](#7-eye-movements)).
- **Iris:** the rest of that plane, out to 5.5 mm (where the plane meets the posterior cornea).
  Seen through the cornea it looks bigger than it is (by about 1.13), so its visible edge is the
  limbus, as in a real eye.
- **Lens:** homogeneous (index 1.42), as in Le Grand's eye, for its refraction. A real lens is a
  gradient index, lower at its surfaces (the cortex) than the 1.42 that gives a uniform lens the
  same power; its two surfaces, which make P3 and P4, reflect with the cortex's index, 1.386
  (Gullstrand's exact eye). With 1.42 they'd reflect about 2.7 times too much. [D456](../decisions/456-lens-surfaces-reflect-with-cortex-index.md)
- **Fundus:** a dark pupil, unless a light is close to the camera's axis ([5](#5-lights)).

The anterior chamber between the posterior cornea and the iris is aqueous. A ray that leaves the
cornea's back surface beyond the iris, or misses it, has hit the limbus: rendered as the dark
limbal ring.

## 3. Iris

Procedural, made to look like an iris in infrared, and **fixed to the eye**: it turns with
torsion, so a torsion stage can be checked against the truth.

Its pattern is defined in the **rubber-sheet** coordinates of Daugman's model: the angle θ around
the optical axis (in the eye, so it turns with it) and the normalized radius
ρ = (r − r_pupil) / (r_iris − r_pupil), 0 at the pupil's edge and 1 at the iris's root. When the
pupil dilates the pattern stretches toward the root, as torsion trackers assume. The pattern, from
the pupil out:

- the **pupillary ruff**, a thin dark rim with a crenellated edge;
- the **collarette** at about a third of the way out, a pale zigzag ring, with a darker band beyond;
- **radial fibers** (trabeculae), about 220 thin wavy strands of slightly different brightness;
- **crypts**, 30 to 40 dark, radially elongated pits, most of them along the collarette;
- **contraction furrows**, concentric dark arcs in the outer third;
- a darker periphery toward the root, and fine noise.

It is drawn once per seed into a table (2048 angles × 256 radii) and read with bilinear
interpolation. The left and right eyes have different irises (`iris_seed`, and + 1000 for the
right eye).

## 4. Eyelids and eyelashes

The **eyelids** are head-fixed: a sphere of 13.8 mm around the center of rotation (just outside the
corneal apex at 13.5 mm, so the eye turns under it), with a hole, the palpebral fissure. A point
on that sphere has an azimuth α (positive toward the nose) and an elevation ε, as seen from the
center of rotation. The fissure runs between the canthi, at α = −55° (temporal, 3° up) and
α = +55° (nasal, 2° down):

- **upper margin:** ε_u(α) = b(α) + (U − b(α)) · sin(π s)^0.7, with s from 0 at one canthus to 1 at
  the other and b(α) the line between the canthi; U is the upper lid's height at the middle;
- **lower margin:** the same with L;
- **lid–eye coordination:** U = U₀ + f · v and L = L₀ + 0.3 f · v, v the eye's vertical angle
  (f = `lid_follow`, 0.8 by default): the upper lid follows the eye down;
- **blinks** (optional, `blinks` per minute): the upper lid comes down to the lower one in 75 ms,
  stays 50 ms and opens in 150 ms;
- skin around the eye: diffuse (albedo 0.5), with a darker margin, a crease about 10° above the upper
  margin, and a flat face (x = 6 mm in H) where rays miss the lid sphere. The skin's shading normal
  turns from the sphere's to the face's away from the eye, and both have the same texture, so the
  sphere's edge doesn't show.

The **eyelashes:** 140 on the upper lid and 40 on the lower, growing from the front edge of the
margin in two or three irregular rows, denser in the middle:

- an upper lash is 3 to 7.5 mm long (longest in the middle, short at the corners), leaves the
  margin pointing forward and 10° to 40° down, and curls up by 35° to 80°, more toward its tip;
- a lower lash is 1.5 to 4 mm, pointing forward and down;
- 0.11 mm thick at the root (upper; 0.06 mm lower), tapering to a fine tip; neighbors grow in clumps
  of two to four that point the same way; each lash a little darker or lighter than the next
  (albedo 0.12 on average: lashes are dark in infrared);
- the roots move with the margins (gaze, blinks). Each lash is a 3D curve of 12 segments drawn in
  front of everything else, with exact coverage: within a lash the most any segment covers a pixel,
  and lashes over each other combine (front-to-back compositing in a fixed order, so the result
  doesn't depend on threads). They come from a fixed seed: the same lashes in every frame.
  `lashes` turns them off; `mascara` makes them about twice as thick, a tenth longer and much darker
  (carbon black absorbs infrared), to test what looks at the lids (PLUGINS-SPEC 24).
  [D141](../decisions/141-mascara-an-option-of-rendered-eyes.md)

They are as dark as the pupil, as on a real eye, and so are the lid's crease and the shaded
corners of the eye: a centroid of every dark pixel lands far from the pupil (70 px or more on the
whole sensor). The pupil's first pass (`oi.pupil_approx.blob`), a blob detector that erodes the
thin dark things away and keeps the blob a pupil's size and shape most darker than its ring, finds
the pupil on the whole sensor, and none under a closed lid in the eye's region
([11](#11-tests-and-what-they-measured)). [D457](../decisions/457-first-pupil-pass-is-a-blob-detector.md),
[D605](../decisions/605-the-quick-first-pass-says-no-pupil-where-nothing-is-darker-than-its-ring-or-the-edge-cuts-it.md)

## 5. Lights

Infrared LEDs: **discs facing the eye** (radius 1.5 mm by default) of uniform brightness, aimed at
the eye's center with a beam that has half its intensity 37° off its axis (cos³). Each LED is
placed as seen from the eye's center of rotation: azimuth (positive to the subject's right),
elevation and distance.

- **Diffuse light:** iris, sclera, skin and lashes are lit by every LED, with the cosine of
  incidence and the inverse square of the distance, plus a little ambient light. The iris's light
  is taken along the straight line to the LED (ignoring the cornea's focusing: it only shades).
- **Specular light:** the Purkinje images are the LEDs **seen in the eye's surfaces**: a camera ray
  that reflects off a surface and hits an LED's disc gets that LED's radiance times the surface's
  **Fresnel** reflectance (unpolarized, exact), times the transmittances on the way in and out.
  What each keeps of the LED's radiance (near normal incidence, with the transmittances): P1
  2.5 %, P2 0.020 %, P3 0.030 %, P4 0.032 %, so P2, P3 and P4 are about 124, 83 and 78 times dimmer
  than P1 (real eyes: P4 "about 100 times dimmer"). The index steps are small: cornea to aqueous
  1.377 to 1.337, aqueous to the lens's cortex 1.337 to 1.386, cortex to vitreous 1.386 to 1.336.
  The truth reports each one's (`reflectance`, [9](#9-ground-truth)).
- **How visible a reflection is** against the iris depends on the light's apparent size, not on
  its power or the exposure (they scale everything together): a reflection shows the LED's
  radiance times its reflectance R, the iris its irradiance, which for a disc of angular radius α
  is about the radiance times πα². So a reflection is about R / (ρ α²) times as bright as an iris
  of albedo ρ. A small, distant light makes even P2 to P4 bright: the dpi setup's LED (5 mm at
  300 mm, α ≈ 1°) gives a P4 about 2.7 times the iris (about 310 gray levels at the default
  exposure, saturated), the goggles' (1.5 mm at 40 mm, α ≈ 2°) a P4 about 0.6 times. A light that
  looks larger from the eye (an LED behind a lens or a diffuser) dims them all: 7.5 mm at 300 mm
  gives a P4 of about 150 with P1 still saturated.
- **Brightness:** `led_power` is the irradiance all the LEDs together give at the eye, whatever
  their distance and number (a far illuminator is a stronger one; four LEDs share it), scaled so
  that the sclera facing them is about 190 gray levels at the default exposure. Light scattered
  around (the goggles, the room) adds 12 % everywhere.
- **Bright pupil:** a light within a few degrees of the camera's direction, as seen from the pupil,
  makes the pupil glow (the retina sends light back toward where it came from):
  the fundus's 7 % plus 1.1 × exp(−(γ / 2.5°)²) of the light, γ that angle (about 220 gray levels
  with *coaxial*). The other presets keep the pupil dark (about 20).

**Presets** (`RenderedEyeParams::lights`, for the tools and tests that draw without a tracker; the source draws the rig's lights, [6.2](#62-the-rigs-cameras-and-lights)). Offsets are from the camera's direction as seen from the eye,
by an angle *a* that depends on the setup (goggles 14°, headset 8°, desk 10°, DPI 16°), mirrored
between the eyes so "temporal" stays temporal. The distance and the disc are the setup's too:
goggles and headset 40 mm and 1.5 mm, desk 480 mm and 6 mm (beside the camera), DPI 300 mm and
5 mm; with a custom setup, 0.6 times the camera's distance and `led_radius`.

| Preset | LEDs | Where |
|---|---|---|
| `one` (default) | 1 | *a* temporal and *a* below the camera (about 20° off its axis with the goggles): one P1 and one P4, well apart |
| `two` | 2 | *a* below the camera, *a* nasal and *a* temporal |
| `ring` | 4 | 1.07 *a* above, below, nasal and temporal of the camera |
| `coaxial` | 1 | 1.5° below the camera, at its distance, beside the lens: a bright pupil |
| `custom` | 0–4 | each camera's `RenderedCameraParams::led` and `leds`, discs of `led_radius` |

## 6. Camera

A **pinhole camera**: position, the point it aims at (the entrance pupil at the primary position,
10.4 mm in front of the center of rotation), the head's up direction, a roll, a focal length and a
pixel size. Image coordinates as everywhere ([SPEC 9.1](SPEC.md#91-image-coordinates-raw-data)):
pixel centers at integers, x right, y down, the principal point at the sensor's center. A camera
seeing the eye through a **hot mirror** sees a mirrored image: it is rendered as a camera at the
mirror image of its position (its virtual position, in front of the eye), with the image flipped
left to right, as hardware would give it, when the source draws the rig's camera (a given camera); the tracker flips it back before anything sees it (PLUGINS-SPEC 8.9),
and the ground truth is of the picture as the pipeline sees it. The presets and the tools draw that picture directly (the Rig tab's previews too: what the app shows later), and the rig a preset makes says `mirror` where its camera
would be behind one. No lens distortion.

**Presets** (`RenderedEyeParams::setup`, for the tools and tests that draw without a tracker; the source draws the rig's cameras, [6.2](#62-the-rigs-cameras-and-lights)); azimuth and elevation are where the camera is, as seen from
the eye (the calibration's `calibration.eye.camera_azimuth` and `camera_elevation`), distance from
the center of rotation:

| Preset | View | Distance | Elevation | Azimuth | Focal length | Pixel | At the pupil |
|---|---|---|---|---|---|---|---|
| `goggles` (default) | hot mirror (mirrored) | 70 mm | −10° | 0° | 8 mm | 6 µm | ≈ 22 px/mm |
| `headset` | direct, from below | 45 mm | −30° | 20° temporal | 2.5 mm | 3 µm | ≈ 22 px/mm |
| `desk` | direct (chin rest) | 500 mm | −15° | 4° nasal | 50 mm | 5.5 µm | ≈ 18 px/mm |
| `dpi` | direct, straight ahead | 380 mm | 0° | 0° | 50 mm | 3.45 µm | ≈ 39 px/mm |
| `custom` | `RenderedCameraParams::mirror` | `.distance` | `.elevation` | `.azimuth` | `.focal_length` | `.pixel_size` | |

The sensor is 640 × 480 by default (`width`, `height`; the rig's `sensor_width` and `sensor_height` give a camera its own), with a hardware ROI, exposure and gain
per camera as in the synthetic source.

### 6.1 Rigs

How many cameras, and which eyes each sees (`RenderedEyeParams::rig` and `rig_eye`, for the tools and tests; the rig's `rig.cameras` and `sees` in a tracker),
for trying the tracker's views ([PLUGINS-SPEC 19](PLUGINS-SPEC.md)) on every arrangement it has to handle:

| Rig | Cameras | What each sees |
|---|---|---|
| `one per eye` (default) | 2 | camera0 the left eye, camera1 the right, placed by the setup |
| `one eye` | 1 | the eye `rig_eye` says (default right), placed by the setup |
| `both eyes` | 1 | both eyes, the subject's left eye on the right half of the image (the camera faces the subject) |
| `three per eye` | 6 | camera0–2 the left eye, camera3–5 the right: the setup's camera, one 20° temporal of it and one 20° nasal |
| `five cameras` | 5 | on a bar 50 cm away and 15° below the eyes, one LED above its middle: camera0 in the middle sees both eyes; camera1 and camera2 in front of the left and right eye, close-ups of the pupil; camera3 and camera4 10° temporal of the left and right eye, the whole eye. Six views |

A camera that sees **both eyes** is placed from the point midway between the eyes' centers of
rotation (`ipd` apart, 63 mm by default) instead of from one eye: on the midline,
55 cm away, 15° below, a 30 mm lens on 5.5 µm pixels (about 0.1 mm per pixel: both eyes fit on a
1280-pixel sensor), its lights beside it (the `custom` setup and lights apply as for the other
rigs, from the midpoint). It is rendered as two scenes on one sensor: each half of the image is
traced in its eye's frame, so each eye is exact and the halves meet at the midline, where there
is only skin; the face's texture is continuous across. Each eye's iris, lids and lashes are its
own whatever camera sees it, so the three cameras of an eye see the same eye.

### 6.2 The rig's cameras and lights

A tracker's rendered source keeps no arrangement of its own (PLUGINS-SPEC 8.15). The rig's settings (`rig.*`: the profile's) say how many
cameras there are and where the lights are, and the source is **handed them once, as a value, when it is opened (Start)**
(`RenderedEyeSource::open`, `hand_rig`); it draws what it was given until the next Start, so changing the rig while tracking moves what
the engine believes and never what the cameras see (a test that wants truth and belief apart sets the rig, starts, then changes it). Each
camera is drawn from its **pose** (`rig.camera<N>.x`, `y`, `z`, `yaw`, `pitch`, `roll` and the mirror: where it is in the rig's frame, from the
point between the eyes), its **lens** (`focal_px` on the renderer's 6 µm pixel; the principal point is the sensor's center and there is no
distortion), its **sensor** (`sensor_width`, `sensor_height`; `source.cameras.rendered.width` and `height` for a camera that gives none), and **which
eyes it draws** (`rig.camera<N>.sees`: the left eye, the right eye, both eyes, the left on the right half of its image; a camera that sees
anything else shows the sensor's noise on black). The eyes are the subject's: `subject.population` and the `source.cameras.rendered.*` eye, look and
movement settings, `ipd` and the head's place, so the subject sits where its eyes are in the rig whatever the rig expected. **Every camera
draws every light of the rig** (`rig.lights` of them, `rig.light<N>.*`, up to 8, discs of `led_radius`, the lights' power `led_power` shared among them, each light with its own axis (its yaw and pitch) and beam fixed in the rig: what it lights, and the brightness of its reflections, follow the angle to its axis, cos^n with half at the beam, 37° by default, and none behind it), where the
presets above give each camera its own; the rig has at most 8 cameras and 8 lights, and a rig with more lights is refused at Start with
the number. What the rig calls fixed to the head or the world is the engine's belief and doesn't move the simulation. The camera's own
settings (`source.cameras.rendered.camera<N>.roi.*`, `exposure`, `gain`), the frame rate, the noise and the blur stay the source's. The preview
of the Rig tab (`rig.preview`) draws one camera of the rig the same way.

The **five cameras** stand on a bar below the eyes, the way a remote tracker sits under a display:
15° below them as they see it, the cameras in front of them 500 mm from their centers of rotation
(483 mm ahead, 129 mm down). [D475](../decisions/475-five-rendered-cameras-on-a-bar.md) Identical 640 × 480 cameras of
4.8 µm pixels with three lenses, and one LED for all of them, 50 mm above the middle camera. Each
camera aims at the entrance pupil of the eye it sees (the middle one at the point between the
two), so it sees the eye from 15° below:

| Camera | Where on the bar | Lens | At the pupil | Field |
|---|---|---|---|---|
| 0, middle | on the midline | 12.5 mm | 0.188 mm/px (5.3 px/mm) | 120 × 90 mm: both eyes, a pupil 24 px wide |
| 1, 2, close-ups | in front of the left and right eye (half the `ipd` from the midline) | 125 mm | 0.0188 mm/px (53 px/mm) | 12 × 9 mm: the pupil and the iris around it, the lower lid at the bottom; a pupil 236 px wide that stays in view over ±15° horizontally and ±10° vertically |
| 3, 4, sides | 10° temporal of the left and right eye, seen from above (85 mm out) | 45 mm | 0.053 mm/px (19 px/mm) | 34 × 25 mm: the whole eye |

The LED is a disc of 5 mm (as the dpi setup's), 5.6° above the middle camera's direction as the
eyes see it: the least that keeps the pupil dark in that camera (closer, the retina's light
starts to show; at 3° the pupil would be about 60 instead of 20). From each eye it is 3.7° nasal
and 9.3° down, 6.8° off its close-up's axis: P1 below the pupil's center and toward the nose, P4
above it, 76 px apart in the close-up at straight-ahead gaze. They meet where the eye's optical
axis, 5° temporal of the line of sight (kappa), points near the LED: 9 px apart at 10° nasal and
10° down, just past the eyes' movements here (±7° vertically; 24 px apart at 5° down), where P4
would be lost in P1. A 5 mm disc 500 mm away is small (0.6° across), so P2, P3 and P4 are
saturated in the close-ups and the side cameras ([5](#5-lights)); in the middle camera, smaller
than a pixel, P4 is about 50. The setup and the
lights apply only when custom: then each camera is the custom setup's `camera<N>` (camera0 placed
from the point between the eyes), lit as with the other rigs.

## 7. Eye movements

Per eye, a function of time only (deterministic):

- **Line of sight** (Fick h, v): smooth pursuit-like sines plus saccade-like steps every 0.6 s
  (within ±12° horizontally, ±7° vertically at `motion` 1), toward a point on the screen at the rig's
  screen distance (`rig.screen.distance`), seen from between the eyes: each eye turns to it from its own place, so the eyes converge as a
  person's do (about 3° nasal for each eye at 600 mm), as they do to a calibration's targets. [D593](../decisions/593-the-rendered-eyes-free-movement-converges-on-the-screen-at-the-rigs-distance.md)
- **Torsion:** Listing's law by default (`listing`): the orientation is the rotation from straight
  ahead about an axis in the frontal plane, which has Fick torsion at oblique positions. On top,
  torsion about the line of sight: a 2° sine at 0.23 Hz (`torsion`, the amplitude).
- **Kappa:** the line of sight is 5° nasal of the optical axis (`kappa`; `kTypicalKappaNasalDeg`), so the
  pupil's center isn't on the line of sight, as in a real eye.
- **Pupil:** `pupil_diameter` (4 mm) with a slow 10 % oscillation (`pupil_variation`, hippus).
- **Lids** follow the vertical gaze ([4](#4-eyelids-and-eyelashes)); optional blinks.
- **Calibration targets:** the source's simulated subject ([PLUGINS-SPEC
  8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), the same for every simulated
  source) looks at them: 0.15 s after a target appears (in the frames' time, from the source's
  newest frame: the same at any pace) each eye's line of sight points at it from that eye's place
  (half of `ipd` to its side, or where the subject's head puts it), and stays (with a tiny
  tremor): a target on a screen at 60 cm turns each eye about 3° inward ([PLUGINS-SPEC
  8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)); a target far away, both
  along the same line. [D246](../decisions/246-the-simulated-subject-once.md)

## 8. Rendering

Per pixel, a ray from the camera's pinhole through the pixel, followed through the scene:

1. The **eyelid sphere**: outside the fissure the ray stops on skin; inside it goes on. Rays that
   miss the sphere hit the face.
2. The **eye**: the corneal cap or the sclera, whichever it meets first (or the dark corner of the
   eye if it meets neither).
3. At the **cornea** the ray splits, and each branch with one reflection is followed to the LEDs:
   reflected at the anterior cornea (**P1**); refracted, reflected at the posterior cornea and back
   out (**P2**); through the aqueous to the iris plane, where the iris stops it (diffuse) or the
   pupil lets it in; reflected at the anterior lens and back out through the pupil (**P3**);
   refracted, reflected at the posterior lens, and back out (**P4**); and on to the fundus.
   The branches back out must pass through the pupil again, or the iris stops them.
4. **Lashes** are drawn last, in front, with exact coverage.

Then the optics' blur (a Gaussian, `optics_blur`, σ in px, on the light before the sensor), exposure and
gain, sensor noise (gray levels, a fixed table read at a position set by the frame number and the
pixel), and the 8-bit sensor's saturation.

**The head is worked out once.** What a ray meets of the head (step 1: the face or the lids' sphere,
where on the margins' parameter *s* and at what elevation, the skin's albedo with its texture, the light
on it) is fixed to the head, the camera and the lights, so it is the same in every frame of a scene: only
the lids' margins move. The renderer keeps it per pixel (a `HeadMap`, found by the scene's head part,
`Head`: the camera, the lights, the orbit, the skin; the newest few maps within 256 MB), made the first
time a camera draws a region and again when the head changes (a setting, a ROI). A frame asks it, for
each pixel, only whether this frame's margins leave the pixel open (then the eye is traced) and how
dark they make the skin near them (the margin's rounded edge within 2.5° of it, the crease about 10°
above the upper margin; beyond them the factors are exactly 1). Nothing in the map depends on the eye
or the lids, so a frame is the same byte for byte as one that works the head out for itself.

**Edges:** one ray per pixel first, keeping what it hit (skin, sclera, limbus, iris, pupil, which
LED reflection). Pixels whose neighbors hit something else (the pupil's edge, the lid margin, the
limbus, a reflection's edge), and a small window around every predicted Purkinje image (so a P4
smaller than a pixel isn't missed), are then rendered again with `samples` × `samples` rays
(4 × 4 by default) and averaged. The face's plane and the lids' sphere are one skin: where the plane
cuts the sphere they join, and that is no edge (the head seen from the front has a seam there that
the picture doesn't show); where the sphere is in front of the plane, the head seen from the
side, the picture jumps and it is an edge. A pixel whose whole neighborhood is in the lids' opening
traces its extra rays straight into the eye, without the lids: their margins can't pass between them.

**Repeatable:** every pixel depends only on the scene, its position and the frame's noise seed;
the result is the same byte for byte whatever the number of threads. **Multithreaded:** rows are
shared among all cores (`threads`, 0 = all).

## 9. Ground truth

`rendered_eye_truth(params, camera, state)`, the same tracer as the image, gives per frame
(full-sensor pixels):

| Truth | What it is | How it's computed |
|---|---|---|
| `pupil_x`, `pupil_y` | **The pupil's center as the camera sees it**: the area centroid of the pupil's image, through the cornea | The image of the pupil's edge: for 360 points of the edge, the pixel whose ray, refracted by both corneal surfaces, lands on that point (Newton's method); then the centroid of that polygon |
| `pupil_area` | Area of that image, px² | Same polygon |
| `pupil_unrefracted_x`, `_y` | The real pupil's centroid as it would be seen **without a cornea** | The edge projected straight into the camera |
| `pupil_edge_visible` | Fraction of the pupil's edge not hidden by the lids | The lids at each edge point |
| `iris_x`, `iris_y`, `iris_width` | The limbus (the iris's visible edge): centroid and width in the image | Projected straight: it's on the outer surface |
| `purkinje[led][k]` | P1–P4 of each LED: position, `found` (a reflection exists), `visible` (not hidden by the iris, the lids or a lash), `reflectance` (the fraction of the LED's radiance it shows) | The pixel whose ray, along that path, leaves the eye straight at the LED's center (Newton's method). A P3 or P4 whose center is behind the iris is found and hidden, where it would be without the iris: part of its disc can still show at the pupil's edge |
| `h`, `v`, `torsion` | The line of sight, Fick, deg, subject's signs | From the orientation |
| `gaze`, `optical_axis`, `orientation` | Unit vectors and the quaternion, head frame | |
| `upper_lid_y`, `lower_lid_y` | The lid margins at the pupil's column, px ([SPEC 10.5](SPEC.md#105-eyelids)) | The margin curves projected |
| `corner_temporal_x/y`, `corner_nasal_x/y` | The eye's corners, where the lids' margins meet, px | The margins' ends projected |
| `upper_lid_deg`, `lower_lid_deg` | Each lid's middle (halfway between the corners), its elevation as seen from the eye's center, deg ([PLUGINS-SPEC 24.10](PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)) | The lids' shape at its middle |
| `mm_per_px` | The image's scale at the pupil | From the camera |
| `center_x`, `center_y` | The center of rotation, where the globe's center is in the image ([PLUGINS-SPEC 8.8.1](PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)) | Projected straight |
| `cornea_x`, `cornea_y` | The anterior cornea's center, 5.7 mm along the optical axis | Projected straight |

The Purkinje positions are the images of the **centers** of the LEDs (the chief rays). The
measured spot is the image of the whole disc, whose centroid is a little off that (the image of a
disc in a curved mirror isn't exactly centered on the image of its center): the tests say by how
much. The truth for P1 matches what the glint stage measures (P1, the first of `oi/glints`: the centroid of the saturated
spot) and P4 their `oi/p4` (the centroid of the spot above the pupil's level).

The source keeps the state of its last frames, so a test (or anything else) can ask for the truth
of a frame it received: `RenderedEyeSource::truth(camera, frame_number)`.

## 10. The source and its settings

The source `oi.cameras.rendered` (the core's: a profile's source type, chosen with `source.set`, its settings under
`source.cameras.rendered.`), class `RenderedEyeSource`. As many cameras as the rig has, drawn as the rig says ([6.2](#62-the-rigs-cameras-and-lights)); two, one eye each, when it
is made with no count: its views give a camera that sees both eyes a half each. Like the synthetic source: hardware timestamps, a movable ROI, exposure and
gain, `grab_full_frame()` for centering the ROI, `subject()` for calibration (the simulated subject the targets are shown to).

| Setting (`source.cameras.rendered.`) | Default | |
|---|---|---|
| `frame_rate` | 60 Hz | Applies at start |
| `width`, `height` | 640, 480 px | The sensor of a camera whose rig entry gives none. Apply at start |
| `ipd` | 63 mm | Between the subject's eyes' centers of rotation (the rig's cameras and lights stay where the rig puts them) |
| `head_x`, `head_y`, `head_z` | 0 mm | Where the subject's head sits from where the rig expects it: forward, to the left, up (PLUGINS-SPEC 8.12); the cameras and lights stay put |
| `head_roll` | 0° | The subject's head rolled, right ear down +, rigidly: one eye higher than the other, and the eyes, their lids and the skin rolled against the rig. The eyes turn in the head's frame (the truth's angles are the head's); one looking at a target turns to it in the head rolled [D180](../decisions/180-eye-model-one-chain-of-poses.md) |
| `eyes_wider` | 0 mm | How much farther apart the subject's eyes are than `ipd` |
| `noise` | 2 gray level | Sensor noise |
| `optics_blur` | 0.5 px | The optics' blur, a Gaussian's σ (not `blur`: that name is the steps' smoothing radius, a whole number of px) |
| `samples` | 4 | Rays per side at edges (1 to 8) |
| `threads` | 0 | 0: all cores |
| `motion` | 1 | Scale of the eye movements (0: still) |
| `torsion` | 2° | Amplitude of torsion about the line of sight |
| `listing` | on | Listing's law |
| `pupil_diameter` | 4 mm | The real pupil (the entrance pupil looks 13 % bigger) |
| `pupil_variation` | 0.1 | Hippus, a fraction of the diameter |
| `kappa` | 5° | Line of sight nasal of the optical axis |
| `upper_lid`, `lower_lid` | 18°, −22° | Lid heights at straight-ahead gaze |
| `lid_follow` | 0.8 | How much the upper lid follows the eye vertically |
| `blinks` | 0 per minute | |
| `lashes` | on | |
| `iris_seed` | 1 | Which iris |
| `led_power`, `led_radius` | 1, 1.5 mm | Brightness of all the lights together; the discs' size |
| `camera<N>.roi.*`, `.exposure`, `.gain` | whole sensor, 0.8 ms, 0 dB | As every camera source, for each of the rig's up to 8 cameras |

The cameras' places and lenses and the lights are not settings of the source: they are the rig's ([6.2](#62-the-rigs-cameras-and-lights)).
The presets' geometry is in code (`rendered_rig()`, `rendered_camera_rig()`, `RenderedEyeSource::rig_shared()`), for the tools and the tests.

**Built-in profiles**, one per rig, with the standard infrared pipeline (`oi.pupil_approx.blob`,
`oi.glints.blob`, `oi.pupil.centroid`) and the eye-model calibration started from the camera's geometry; each carries its rig's values
(`rig.cameras`, `rig.camera<N>.*`, `rig.lights`, `rig.light<N>.*`), written once from the presets of the table's rig, and `led_radius` where the preset's
discs are not 1.5 mm:

| Profile | Rig | Rate | Hardware ROI | Calibration starts at |
|---|---|---|---|---|
| "Realistic synthetic eyes, one camera per eye" | `one per eye` | 60 Hz | 320 × 240 on each eye (x 140 and 180, y 150): a quarter of the pixels to render | 0.045 mm/px, camera 10° below |
| "Realistic synthetic eyes, one camera on one eye" | `one eye`, the right | 60 Hz | 320 × 240 (x 180, y 150) | the same |
| "Realistic synthetic eyes, one camera for both eyes" | `both eyes`, 1280 × 480 sensor | 60 Hz | 1280 × 240 (y 120) | 0.099 mm/px, camera 15° below |
| "Realistic synthetic eyes, three cameras per eye" | `three per eye` | 30 Hz (six images to render) | 320 × 240 on each | each eye's first camera, the goggles': 0.045 mm/px, 10° below |
| "Realistic synthetic eyes, five cameras" | `five cameras` | 20 Hz (two whole close-ups to render) | the middle camera 640 × 160 (y 160); the close-ups whole; the sides 400 × 240 around each eye | each eye's first view, the middle camera's: 0.188 mm/px, 15° below |

**Tool:** `openiris2-render --out DIR [--setup …] [--lights …] [--rig …] [--camera N] [--times 0,0.5] [--gaze h,v]
[--overlay] [--bench N]` writes frames as PGM (PPM with the truth drawn on them), prints their
ground truth, and times the renderer. `openiris2-render --eye-model-figure FILE` writes the eye
model's figure ([PLUGINS-SPEC 8.5.3](PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)):
a rendered eye with the default eye model of the same eye drawn over it, through the same camera.
`openiris2-render --portrait FILE [--population NAME]` writes an eye population's portrait, the
Eye model tab's picture ([PLUGINS-SPEC 8.5.4](PLUGINS-SPEC.md#854-the-eye-population)): both eyes from the front, one
camera on the midline 6 eye distances away, one light 0.6 below it (5.7° off the camera's axis: a dark pupil, P1 just under it), the lines of sight
straight ahead (at infinity), framed as the eyes' distance plus 3.2 globe radii wide. `EyeSurfaces::from_population` is the eye; the
renderer's skin, lids and lashes are Le Grand's, scaled with it.

### 10.1 Real time: the rig's cameras together

A frame's number fixes its time (`hw_timestamp` = number / frame rate, from where the rate last
changed) and so the eyes in it; offline (`as_fast_as_possible`) every camera renders every frame.
In real time a frame is rendered at its time, and when the computer can't keep up, frames are
lost, as by a camera whose SDK buffer (50 ms) overflows. The rig's cameras are triggered together,
so they lose the same frames and every frame one keeps the others have too: the tracker's frame
sets stay complete (it pairs frames by number). [D476](../decisions/476-rig-cameras-lose-the-same-frames.md)

The rig keeps one list of the frames it takes. The first camera to need a frame after the rig's
newest decides the next: the next number, or, more than the buffer late, the frame now due. The
other cameras take the rig's frames after their last, in order, so each renders the same ones.
Rendering shares all the cores, so when every render is late the cameras finish one after another:
before deciding, a camera waits for those still on the frame before the newest. One that is
rendering it comes soon; one away in the tracker longer than 0.25 s is left behind (a camera that
has stopped holds the rig once), and when it comes back, if its next frame has left its buffer, it
takes the rig's newest. The first camera to render a frame computes the eyes in it, and the others
show the same eyes (the target's appearance, [10](#10-the-source-and-its-settings), goes by the
clock, not by frame time).

## 11. Tests and what they measured

`tests/test_rendered_eye.cpp`:

- **Repeatable:** the same frame twice, and with 1 and with all threads, is the same byte for
  byte; a ROI is that part of the full frame.
- **Pupil:** the pipeline's pupil (the first pass, then `oi.pupil.centroid`, with the eye's region and
  maximum radius a user would set) on rendered frames at nine gaze positions up to 15°, against
  the true center seen through the cornea, and how far the real pupil's center would be without
  refraction.
- **The first pass on the whole sensor,** lashes, crease and dark corners in view, default
  settings: at six gazes with the lids following them, on both eyes. And `camera.center_roi`, which
  finds the eye that way, from a ROI on the lashes. And the upper lid sweeping shut at four gazes, in
  the iris's box: no pupil while the pupil's edge is hidden, the pupil while it shows. (On the whole
  sensor the eye's shaded corner is still taken in 21 of those 33 frames (before D605, 33): an eye region
  leaves it out.)
- **Glints:** P1 measured as the centroid of the saturated spot, P4 as the centroid of the dim spot
  above the pupil's level (the P4 stages' method), against the truth; P4 − P1 against rotation.
- **Reflections' brightness:** P1 to P4's reflectances against Fresnel's from the index steps, and
  P3 and P4 in the image against P1 (P1 at a low LED power, unsaturated; P3 and P4 at a higher
  one). A P3 behind the iris, at the pupil's edge, is found and hidden.
- **Torsion:** the iris pattern's rotation between two frames (polar profile around the pupil,
  circular cross-correlation), against the truth.
- **The head's map:** a region the map wasn't made for is the same part of the picture as a frame that used the kept
  map (the lids moved a long way between them); a change of the head (a roll, the lights' power) makes another picture
  of the skin, and the old head's comes back with it, byte for byte ([8](#8-rendering)).
- **Presets:** every setup with every light preset renders a pupil and the P1 of every LED.
- **The source** (frames, ROI, truth by frame number, a preset change) and **the tracker** with the
  built-in profile: the whole pipeline's pupil against the truth of the same frames.
- **Real time, slow:** six cameras at 100 Hz, each taken every 60 to 85 ms (a busy computer, each
  camera at its own pace): they lose most frames, each frame at its number's time, and at least
  90 % of the frames any camera keeps every camera keeps ([10.1](#101-real-time-the-rigs-cameras-together)).
- **Speed:** time per frame at 640 × 480.

### 11.1 Measured

On the development Mac (M2 Pro, 10 cores), while other heavy work shared it:

| What | Result |
|---|---|
| Pupil, refined, against the truth through the cornea | within 0.27 px (no noise) and 0.28 px (noise 2) |
| How far the cornea moves the pupil's centroid (refracted vs. projected straight) | 1.5 to 6.5 px (0.07 to 0.29 mm), growing with the angle between gaze and camera |
| The whole tracker (profile, first pass included) against the truth | within 0.75 px |
| The first pass on the whole sensor, lashes in view | within 0.5 px of the pupil (refined: 0.5 px); a centroid of all dark pixels: 73 px or more |
| The first pass in the iris's box, the upper lid sweeping shut | a pupil taken in none of 33 frames with the pupil's edge hidden, and found, within 0.4 px, in all 31 with it showing; before D605, in 10 of the 33 |
| P1, centroid of the saturated spot | within 0.27 px (the image of a disc in a curved mirror isn't centered on its center's image) |
| P4, centroid above the pupil's level | within 0.08 px (0.13 px with noise) |
| P2, P3, P4 against P1 | reflectances 124, 83 and 78 times dimmer, within 3 % of Fresnel's; in the image P3 and P4 at 1.00 and 0.99 of their reflectances' ratio to P1 |
| P4 − P1 | 31 px horizontally over 10° of gaze; P4 moves almost as much as the pupil, P1 about half |
| Torsion of 5° and −3° | measured 4.98° and −2.98° in the image as it is drawn (mirrored; after the tracker's flip, the other sign) |
| 640 × 480, all cores | 15 ms per frame on a busy Mac (load 25 to 60), where the renderer before the head was kept ([8](#8-rendering), D577) took 34 ms in the same runs (9 to 10 ms before it, on a quiet Mac) |
| 640 × 480, one core, CPU per frame | 33 to 40 ms against 88 ms before D577, side by side on a busy Mac (2.2 to 2.7 times less; 56 ms before it, on a quiet Mac) |
| 640 × 480, one core, `samples` 2 and 1 | 20 to 23 ms and 19 ms, against 69 and 66 ms before: the edge pass is about 45 % of a frame at `samples` 4, and the floor (the first pass, the lashes, the blur) about 19 ms |
| Where one core's frame goes (`samples` 4) | the edge pass about 45 %, the first pass about 36 % (the eye: the iris about half of its rays' time, the pupil with its four reflections nearly a third, the sclera a sixth); the lashes, the edge test, the blur and the sensor together about 11 %; the head and the scene about 8 % |
| The image against the renderer before D577 (110 frames, 24 scenarios) | 0.05 % of the pixels differ, all on the face's seam with the lids' sphere, no longer averaged over `samples` × `samples` rays: 1 gray level except 284 pixels of 2 to 4 (the fur look, and the five-camera rig's middle camera, whose pixels are wide); every other pixel is the same byte |
| The first frame of an iris | about 50 ms more (the iris's table is made once per seed) |
| The five cameras' profile, each of its six views against the truth (200 frame sets, the bar 15° below) | within 0.24 px, every view (0.045 mm in the middle camera, 0.004 mm in a close-up) |

So the rendered eyes run **live** at the profile's 60 Hz (two 320 × 240 ROIs), and at 50 Hz
with both full 640 × 480 sensors (measured before D577 at 9 to 10 ms a frame; now 2.2 to 2.7 times less). Faster rates are for offline processing (`as_fast_as_possible`),
which gets every frame.

On a busy computer (12 busy loops on the 10 cores, with other work), live, the rig's frames
([10.1](#101-real-time-the-rigs-cameras-together)) give steady frame sets and none without a
partner:

| Profile | Frame sets a second, steady |
|---|---|
| "…three cameras per eye", 30 Hz | 12 |
| "Synthetic DPI rig (realistic)", 2 cameras at 100 Hz | 24 |

The cameras lose frames (the six, 18 of their 30 a second), the same ones. In the slow-computer
test, the frames every camera kept: 21 of 21.

The five cameras, 15 s live at the profile's 20 Hz with other work on the computer (load 18 to 20):
12.9 frame sets a second, none without a partner. The two whole close-ups are most of a
frame set's rendering: 15 ms each at 640 × 480 at a load of 5, 26 ms at 18 with the lower lid's
lashes in view.

What the tests show about the pipeline: a P1 on the pupil's edge costs the refined pupil little
(under 0.3 px here). Still needing an eye region or a lower threshold: skin wider than the pupil
and as dark (the headset preset's far corner, gray 23 against the pupil's 26), and an iris shaded
to the threshold at 25° gaze away from the LED.

## 12. The simple model

The simple model draws the five cameras at 500 Hz and the rig window's previews cheaply; it is
the first step to one synthetic source with a toggle (PLUGINS-SPEC 21.2).
[D477](../decisions/477-rendered-eyes-simple-model-flat-shapes.md)

`source.cameras.rendered.model`: `ray traced` (sections 2 to 9) or `simple`. The simple model draws the same
scene, from the same parameters: the eyes, their movements, the rigs, cameras and lights, and the
same ground truth (section 9). It traces no rays at the pixels; each frame it finds outlines, then
fills them:

- **The lids:** each margin projected at 96 points; per column, the rows between them are open,
  with half a pixel of edge. Beyond the corners, skin.
- **The globe, the iris and the pupil:** the sclera's sphere, the limbus's circle and the real
  pupil's circle projected **straight** (no cornea), each a conic in the image: per row, the
  columns inside come from its quadratic, and only the pixels near its edge take the part they
  cover (from the distance to the edge, to first order). Inside the opening: the canthus, then the
  sclera where the globe is, the iris, the pupil.
- **Flat levels** from the scene's own lights, as the ray tracer shades on average: the skin at
  the lids (facing out), the sclera around the limbus, the iris's mean albedo lit at its middle
  (times 0.97 through the cornea), the fundus. No texture, no shading across a surface, no lashes.
- **P1 to P4** where the Purkinje solver puts them (section 9; no search when its first guess
  fails, so one hidden behind the iris isn't drawn): a disc the size of the LED as its surface
  mirrors it (radius R, focal length R / 2), as bright as its Fresnel weight, or under a pixel,
  its light spread by the blur (`optics_blur`, at least 0.5 px).
- Then exposure, gain and the same sensor noise. Each camera on its own thread (`threads` and
  `samples` are the ray tracer's).

**Its truth:** the pupil is drawn projected straight, so its truth is too: `pupil_x`, `pupil_y` and
its area are the straight projection's (`pupil_unrefracted_*`). Everything else is as ray traced.
The pupil is smaller and in a slightly different place than through the cornea (on the goggles
about 13 % smaller), and gaze from a model of the cornea's refraction sees a different eye.

**Measured** (`tests/test_rendered_eye.cpp`, the `simple` cases, a machine shared with other work):

| | |
|---|---|
| A frame, one core | 0.25 to 0.32 ms the middle and side cameras, 0.44 to 0.56 ms the close-ups (their eye fills the sensor), at 640 × 480 and at 720 × 450 |
| Five cameras at 500 Hz | about 0.9 to 1 core for drawing, at 720 × 450 each |
| Every rig's profile, each view's pupil | within 0.05 to 0.17 px of the truth (ray traced: 1.5 px allowed) |
| P1 and P4, the pupil | within 0.3 px of the truth |
| Gray levels against the ray tracer (five cameras) | the skin 147 (ray traced 143), the sclera 157 (156 to 160), the pupil 20 (20), the iris 117 (128 to 131) |

Live, the profile **"Simple synthetic eyes, five cameras, 500 Hz"** (`openiris2-bench --profile`,
10 s, the machine's load 34 from other work): 4,954 frame sets drawn (about 495 a second, none
unpaired, 4 % lost to camera gaps), about 2 cores in all; the tracking kept 193 of them a second
(4.1 ms per frame set, its six views in parallel), so at these views' settings tracking, not
drawing, is what holds 500 Hz back.

## 13. Simplifications and what could come next

- **Pinhole camera:** no depth of field and no lens distortion; the blur is the same everywhere.
  P3, out of focus in a real camera, is sharp here. The reflections' images lie at different
  depths (paraxial, behind the corneal apex): P1 3.4 to 3.8 mm, P2 3.3 to 3.5, P4 4.1 to 4.4, P3
  9.1 to 10.5. A camera focused on the pupil (3.6 mm) keeps P1, P2 and P4 sharp and blurs P3: with
  the dpi setup's 50 mm lens at f/2.8 it would be in focus within ±0.5 mm and blur P3 over about
  15 px (Ryan's 100 mm lens at 57 cm: ±0.25 mm, about 28 px); the goggles at f/2, ±0.6 mm and 9 px.
  A depth of field for the reflections (each drawn larger and dimmer by its defocus, the same light
  in all) would make P3 the faint glow it is in real images.
- **Spheres:** no corneal asphericity, no gradient-index lens, no tear-film irregularities.
- **Lighting:** the light reaching the iris isn't refracted; nothing casts shadows (the lids don't
  shadow the eye); an LED's beam is the same shape for all LEDs, and LEDs aren't hidden by the lids.
- **Lashes** have no sheen and aren't lit from behind; they don't move with blinks other than with
  the margin.
- **No tear meniscus** (the bright line along the lower lid), no caruncle detail, no blood vessels.
- **Vergence is the line of sight's, not the eyes':** the free movement converges on the screen at the rig's distance; the eyes' own movements are not modeled (no vergence movements, no fixation disparity).
- **Gray levels**, not photons: the noise is Gaussian and doesn't depend on brightness.
