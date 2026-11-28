# D516. The pipeline never sees a mirror: the flip is a correction on the frames, like rotation

- **Date:** 2026-11-27
- **Who:** the PI (the rule); Claude for the details below (issue #98, first step of #97)
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)

For the data pipeline mirrors do not exist: every image the views, the steps, the recordings and the models see is as if a virtual camera saw the eye
directly. A camera behind a hot mirror gets its frames flipped left to right in the same pass as `rotation` (`Frame::correct`: turned, then flipped,
one copy), so `rig.camera<N>.mirror` is read by the tracker's grab loop and nothing else in the pipeline. The model's mirrored branches are deleted:
`Camera::lens.mirrored`, `image_right()`, `EyeCamera::direct_view` and the `direct` argument of `camera_from_globe`, `camera_seen_along` and
`eye_camera_of_axes`, the `mirrored` key of the eye model's camera, the torsion's sign by mirror, the eyelids' nasal side by mirror, the dot grid's
`mirrored` and the check against the rig, the mirror of the nose in the views.

Details Claude chose:

- **The stored pose numbers stay.** The flipped image is the plain camera at the stored pose (its body's right is its image's right), so no
  profile's pose changes. The lens's `principal_x` is now in the corrected image; the one lens centre a profile carries (the demo rigs, a
  calibration) is read in that image from now on, so a calibrated profile whose centre was off the sensor's middle would have it flipped (none in the tree).
- **Order: turned, then flipped.** The mirror and the pose describe the image as turned, as they did; `corrected_rect()` is the one function that
  places a rectangle (a region, a ROI) on the corrected image, and `uncorrected_rect()` its inverse.
- **A change of `mirror` while tracking behaves like a change of `rotation`** (`Tracker::remount_camera`, the old `rotate_camera`): by a person, the live
  side is rebuilt, the eyes' regions move with the image and the models are forgotten; the frame says whether it was flipped (`FrameInfo::mirrored`) and a
  frame corrected by what the camera no longer has is dropped. A recording stores the corrected frames and plays back with `rotation` 0 and `mirror` off.
- **The rendered eyes draw the world as the rig says at Start** (a camera with `mirror` gets a mirrored picture, as hardware would), and the tracker's
  flip corrects it; a mismatch after a live change shows until restart, like any rig change in a simulation (8.15). The Rig tab's previews draw the
  corrected picture, what the pipeline sees.
- **The printed grid no longer says "the grid looks mirrored".** That check compared the image with the rig's mirror; with the flip in the frames it
  has nothing left to compare, and a mismatch shows as the N on the wrong side (the nose overlay) and as a poor fit. The Rig tab's 3D graphic still
  draws a camera behind a mirror dashed: it is the physical rig, which #97 replaces by real mirror positions.
- Not here: real mirror positions, the virtual-camera function, lights behind the mirror, the 3D path (#97).
