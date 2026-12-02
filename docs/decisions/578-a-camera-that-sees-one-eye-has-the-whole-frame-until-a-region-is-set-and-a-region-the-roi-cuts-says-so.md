# D578: A camera that sees one eye has the whole frame until a region is set deliberately, and a region the ROI cuts says so

2026-12-01. The PI: "in cameras that see only one eye, the eye region should be optional. Or at least
it should always be full frame unless specified otherwise", and "the problem is when sometimes moving
the ROI, then the eye region gets cropped."

**Found.** The setting was already optional (`eyes.<eye>.*` all 0 is *Automatic*: all the camera
sends when it sees one eye). The Cameras view made it not so:

1. It drew the automatic region as a box with handles on every camera, and any click inside it, not
   only a drag, ran `make_custom`: it wrote the region *as visible then* (the frame, cut to the ROI at
   that moment) into the settings. One click and the eye had a stored region.
2. `make_custom` wrote **both** eyes' regions, so a click on camera 0's frame also fixed the right
   eye's region on camera 1.
3. A stored region is in sensor pixels (D350) and the core cuts it to what the camera sends. A region
   written while the ROI was one place and read with the ROI in another is cut, to a part of the
   frame or, wholly outside, ignored. Moving the ROI (arrows, Center eye, Full sensor) was therefore
   what showed the crop; the click was what made it.
4. Nothing said when a stored region was being cut.

**Decided.**

- **A one-eye camera is the whole frame, whatever its ROI, until a region is set.** In the Cameras
  view it shows no box to drag: a chip, *Left eye · whole frame*, and **Set region**, which puts the
  region on the frame to drag and resize. With a region set, **Full frame** removes it (all 0 again).
  A click inside the frame sets nothing.
- **Dragging fixes only the eyes of the camera dragged.** The other eye's camera keeps what it has.
  A camera that sees both eyes keeps its two boxes (they are what separates the eyes), and a drag
  there fixes both halves, as before.
- **A region is still stored on the sensor and cut to what the camera sends (D350, unchanged)**, but
  a cut is said: under the camera, *Left eye region is cut by the ROI* (or, wholly outside, *is outside
  the ROI: the whole frame is used*), with **Full frame** beside it. Nothing is moved or reset behind
  the person's back.
- No setting, default, name or file changes: `eyes.*` is changing (not promised), all 0 is still
  Automatic, a profile with a region still has it, the 0.2 fixtures (regions all 0) open as before,
  and a recording stores each view's region as before.

**Considered, not taken.** A region stored relative to the ROI (it would never be cut, but it changes
what `eyes.*` and the recorded regions mean, and D350 says a shadow stays where it is on the sensor);
a region that moves with the ROI always (D367 does it while following, where it is the point; elsewhere
it would move a shadow's exclusion off the shadow); clearing a cut region by itself (a hidden
correction).

**Spec.** [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view), [UI-SPEC 13.3](../spec/UI-SPEC.md).
