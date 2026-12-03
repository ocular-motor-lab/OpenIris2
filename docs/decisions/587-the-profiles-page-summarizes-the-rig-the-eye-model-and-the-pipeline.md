# D587: The Profiles page summarizes the rig, the eye model and the pipeline of the profile selected

2026-12-02. The PI, on the Profiles tab (D586): "show more details about the profile: some stuff from the rig, a summary of the
cameras and lights and display, a summary of the eye model, and a summary of the pipeline." A thumbnail of each of the three was
considered and refused: "too much for sure".

**Decided.** The page of the profile selected has a card, *What it holds*, of text lines: **Cameras** (how many, what each sees),
**Lights**, **Display** (its width and distance, or the monitor's own size), **Eye model** (the population, "(edited)" when edited,
and its globe radius), **Source** (the camera type), and **Tracking**, **Calibration**, **Analysis** (the steps by title, in
order). A profile that states no rig (a built-in one that takes it from its camera type) says so in one line instead.

**New command `profile.read {name}`** (changing, not stable): a profile's content as its file holds it, without loading it. The
one in use is as `profile.export` gives it, so unsaved changes show; another is the built-in profile's, the recording's own, or the
user's file. This replaces D586's note that only the profile in use could be described: the summary works for every profile. **Copy** therefore copies any profile (the PI: "copy should copy any"): `profile.read` then `profile.import` under the new name, then loaded, with the Data pipeline opened. **Export…** stays the profile in use only (the PI: "export just the active one"). This revises D586's note on Copy.

**Not taken.** Thumbnails (the rig's 3D view, the eye drawing, the pipeline diagram). Loading each profile to read it (it would
change the setup in use).

Spec: UI-SPEC 4, 13.1; ENGINE-SPEC 5.6; remote.md.
