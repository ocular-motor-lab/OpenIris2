# D581: A profile is exported to one JSON file and loaded from one

2026-12-01. The PI: "profiles should have options to load and export". The PI moves profiles
between a Mac laptop, a Varjo Windows machine, a Windows dev machine and two DPI rigs.

**Found.** A profile the app saves is one self-contained JSON: the source, the steps, the settings
(the rig with them, camera serials included) and the monitor panels. It names no calibration file,
eye model or recording: Save never writes `calibration_files` (calibrations belong to the subject,
SPEC 13.1). Only a built-in profile such as *Demo video*, or one typed by hand, names them, relative
to the file or the sample videos (the PI: "the rare example"). So nothing needs bundling. Moving the
file by hand worked already (the user manual said so) but needed the profiles folder's path and a
file name equal to the profile's.

**Decided.**
- **One JSON file, no zip.** **Export…** writes the profile in use as it is now (unsaved changes
  included, as Save as… would write it) to a file chosen in the system's dialog. A built-in profile
  exports as a copy: its content under its own name.
- **Load…** reads a file of any version the app opens (`openiris2_profile` as the app checks it:
  another version is refused saying what changed), puts a copy in the user's profiles folder and
  loads it. The file is left where it is. Loading a profile whose steps need a plugin that is off
  asks as choosing it in the list does.
- **A name already there:** *Replace*, *Keep both* (saved as "Name 2", then "Name 3"…) or *Cancel*.
  A built-in name, or "As recorded", only offers *Keep both*.
- Two buttons in Settings · Profile beside Save as…; the start screen has none.
- The dialogs are the app's; the engine holds the content: `profile.export` returns it and
  `profile.import {profile, name?, replace?}` adds it, so it works with the engine on another
  computer and from a script. Both are changing, not in the stable list. `profile.import` does not
  load: `profile.load` does.
- A file that names a missing calibration file loads and says so, as any profile does. Nothing says
  that a rig's camera serials differ on another computer (not built).

Rejected: a zip bundle (nothing the app writes needs it); Load that opens the file in place (two
copies of the truth, and `profile.load` takes names); Load or Export on the start screen (more
buttons).
