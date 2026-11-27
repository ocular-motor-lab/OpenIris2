# D255. The center is shown again last, and the first target stays longer

- **Date:** 2026-11-23
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.4](../spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)

Two requests from the PI on 2026-11-23, on the XR-4's recordings, built the same day (commits 9bec684 and e52b1c7).

The center repeated at the end: *"fixation number 1 was not collected very good … Add always a repeat of the center fixation at the end"* (the first look is often late). With more than one target, in every mode, the center is shown again last, to the same eyes: a target of its own (N + 1 shown, 2N + 2 monocular), both looks fitted (`shown_to_eyes`). See [D209](209-which-eye-sees-each-target.md).

The first target longer: *"the first target is too quick"* (the subject is still finding it). `calibration.first_settle` (1 s by default) is added to the first target's settle, under *Start calibration*'s *Options*.
