# The rig and the eye model

Two of the profile's three views ([set up a profile](profiles.md)). The **rig** says where the cameras, the lights
and the screen are; the **eye model** says what an eye is like. The tracker uses both to turn a picture into
an eye position, and a calibration refines them.

## The rig

*Settings, Active profile, Rig.* On the left, a 3D drawing of the rig (drag to turn, Ctrl or Cmd and the wheel to zoom,
right-drag to move, double-click to reset; *Reset*, *Front*, *Side* and *Top* are buttons) and under it
**what each camera would see**: a typical subject looking at the center of the screen, with the rig as it is. They are drawn again at each
change, so you can move a camera or a light and watch the reflections move. Clicking a picture goes to that camera's card.

![The Rig tab: the rig drawn in 3D, what each camera would see, and the cameras' cards](../media/app-rig.png)

On the right, from the top:

- **Add camera** and **Add light.** Grey while tracking, and at the limit of the camera type.
- **Cameras.** The camera type, read only: one type for all the cameras, chosen when the profile was made.
- **Camera calibration** (below).
- **A card for each camera**, titled with the eye it sees (*sees left eye*) and, under it, *N mm from the cornea,
  a pixel is X mm*: what that camera's rig makes of its picture.
- **A card for each light**, the screen, and the head.

| Row | What it is |
|---|---|
| **Fixed to** | What the camera is attached to: the *head* or the *world* |
| **Mirror** | Whether the picture is mirrored, as it is when the camera sees the eye in a mirror (on by default) |
| **Rotation** | The picture turned by 0, 90, 180 or 270 degrees |
| **Place** (x y z, mm) | Where the camera is. The distances shown are from the tip of a typical cornea |
| **Angles** (yaw pitch roll, deg) and **Aim** | Where it points. *Aim* sets it for you: *At the left eye*, *At the right eye*, *At the point between the eyes*, or *Custom angle* |
| **Focal px** | The lens, in pixels (see *camera calibration*) |
| **Sensor** | The picture's size in pixels |
| *Lens center and distortion* | The lens's center and its distortion terms, closed by default |
| **Light:** Place, Angles (yaw, pitch), Aim, **Beam** (deg) | A light, and the width of its beam |
| **Screen:** display, distance, width | The display for the targets, how far it is and how wide |
| **Head:** forward, left, up, yaw, pitch, roll | How far the head may be from where it nominally is. Zero holds it |

Which eye a camera sees (`rig.camera0.sees`…) is set on the *Cameras* tab while tracking, not here. Exposure, gain,
the region and the frame rate are the source's settings, in the *Data pipeline*'s source card and on the *Cameras*
tab. You can change the rig while tracking, not while recording; the number of cameras only when idle (`rig.cameras`).

### Camera calibration

The card says which it is: *calibration typed in*, *approximated by the iris's size*, *calibrated with the printed dot
grid*, or *not calibrated*. Typing any measured number sets *typed in*.

- **By the iris** needs a picture: it holds a frame, and you drag a circle from the pupil's center to the edge of the iris (or type
  the iris's width in the picture, in pixels). It sets the lens's focal length only, assuming the iris is of a typical width;
  the camera's distance is the rig's.
- **With the printed dot grid** is three steps (*What's needed*, *Views of the page*, *Results*). You print the page (two 150 mm
  rulers), measure them, and say how far behind the page the eye's center is and how far the camera is; then show the grid to the
  camera in several positions. It can fit the lens's radial distortion too.
- **Forget** sets the cameras to *not calibrated* and keeps their numbers.

## The eye model

*Settings, Active profile, Eye model.* **Kind of eye** is a list: the human eye, Le Grand's schematic eye, and the
eyes of the rhesus macaque, the common marmoset, the domestic cat, the mouse, the ferret and the rat (setting
`subject.population`). On the left, a section of the eye to scale (hover a row of the table to light its part) and a
picture of both eyes made from the model.

![The Eye model tab: the eye to scale, a picture of both eyes and the table of its parts](../media/app-eye-model.png)

The table has two columns: **Typical**, the value for this kind of eye, and **± how far a calibration may move it**,
where a calibration may take that value to fit one person. A zero holds it.

| Part | What it is |
|---|---|
| **Size** | The globe's radius R (typing it scales every part that follows R), the iris's width, the cornea's radius, how far behind the limbus plane the pupil is, the distance between the eyes, the smallest and the largest pupil |
| **Lens, for P4** | The lens's place, thickness, surface radii and indexes: the fourth Purkinje image |
| **Alpha** | The angle between the eye's optical axis (the cornea's and lens's, which P1 and P4 follow) and the line of sight, horizontal and vertical |
| **Kappa** | The angle between the pupil's axis and the line of sight, horizontal and vertical; a calibration with P4 fits it, and the pupil sits off the optical axis by alpha less kappa |
| **Vertical to horizontal ratio** | The ratio of how far the pupil moves for a turn up to how far it moves for the same turn aside (1 is one center of rotation; a ± of 0 holds it) |
| **Follows from the above** | Values worked out from the rest (the limbus plane, the pupil's distance, the cornea's apex), not typed |

A change you make keeps a copy of the kind as **<kind> (edited)**, with **Reset to <kind>** to go back. A number the
model refuses says *Not changed* and why. You can change the eye while tracking, not while recording.
