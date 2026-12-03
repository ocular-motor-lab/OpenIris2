# The Teledyne cameras' profiles

Each file is a profile this plugin brings (PLUGINS-SPEC 22.4), listed under *Teledyne cameras* on
the start screen (the PI, 2026-11-15: "we are missing a bunch of profiles for IR cameras"). The
ways infrared cameras are put on the eyes, as the realistic synthetic eyes' rigs are: one camera
per eye, one camera on one eye, one camera for both eyes, five cameras on a bar, and the DPI binocular rig. They set the
cameras, what each sees and the rate; the serials, the ROIs and the rig are each lab's, set once
and saved in a profile of their own.

- **One per eye:** two cameras wired so camera 0 triggers camera 1 (docs/hardware.md), at 500 Hz:
  the BFS-U3-04S2M reaches it at 720 × 450.
- **One eye:** 500 Hz, the right eye; Sees picks the other.
- **Both eyes:** 250 Hz, a wider image across both eyes; each eye is tracked in its region.
- **Five on a bar:** the realistic synthetic eyes' five-camera rig on real cameras, at 500 Hz:
  camera 0 in the middle sees both eyes, cameras 1 and 2 zoom in on the left and right pupil, 3
  and 4 see the left and right eye from 10° temporal; camera 0 triggers the other four. Six
  views, each with the pupil sizes of the rig's magnifications (as the rendered profile's). At
  720 × 450 each camera sends 162 MB/s: at most two on each USB 3 controller (docs/hardware.md).

- **DPI binocular rig:** one camera per eye at 500 Hz with P4 (the core's `oi.p4.blob` and the eye model with `use_p4`, Ryan
  Ressmeyer's method: [P4-SPEC](../../../docs/spec/P4-SPEC.md)); the serials are each lab's. Not yet checked on real images with P4.
