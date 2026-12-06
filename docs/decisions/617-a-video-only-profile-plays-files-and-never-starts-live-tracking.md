# D617. A video-only profile plays files and never starts live tracking

- **Date:** 2026-12-06
- **Who:** the PI, with Claude
- **Spec:** [SPEC 13.1](../spec/SPEC.md#131-profiles), [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins), [UI-SPEC 4](../spec/UI-SPEC.md#4-setup)
- **Related:** [D615](615-the-eyelink-profiles-are-on-the-standard-cameras-with-the-pictures-own-size-and-one-assumed-scale.md), [D612](612-the-eyelink-plugin-reads-eye-images-saved-as-folders-of-jpegs.md)

**What the PI said:** "I do think we need video only profiles. That's what the eyelink ones would be. Then hitting start should be
disabled."

**The problem.** The EyeLink profiles (D615) are on the standard cameras, which only stand in for the file, because a profile
cannot name a file reader. Pressing Start on one opened a real camera the EyeLink pictures have nothing to do with.

**Decision.** A profile may say `"video_only": true` (optional; a boolean, checked by `validate_profile`; the format's version
does not change, as for `monitor`). The engine keeps it with the profile in use (saved and exported with it, so a copy is
video-only too; loading another profile or an "as recorded" one leaves it) and:

- `tracking.start` is refused with one reason (`kVideoOnlyReason`) while the profile is video-only and **no file is open**; with a
  file open, Play and Process work and so does Start, as for any profile. Nothing is opened before the refusal.
- `profile.list` gives `video_only` (when true); `profile.status` gives `video_only` and `start_refused` (the reason, or empty),
  the one thing an interface needs; the app turns **Start** off with that text as its tooltip, and the camera-way buttons of
  Calibrate (which start tracking first) with it.

**Where the fact lives, and why.** In the profile, not in the source or the plugin: the source (`oi.cameras.standard`) is a live
source that this profile merely uses as a stand-in, and a plugin may bring both kinds of profiles. Nothing is special-cased for
EyeLink: the two EyeLink profile files say it, as any other profile could.

**Not taken.** A `video_only` source flag (the standard cameras are live); naming the file reader in the profile (profiles
cannot, D615); a hidden Start (the user should see why).
