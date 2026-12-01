# D557. The user manual is two guides: one for recording sessions, one for setting up profiles

- **Date:** 2026-11-30
- **Who:** the PI: "the site is missing the most important manual, the user one, which should have two users, one just for doing recordings, the other to configure profiles"
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Follows:** [D555](555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md) (the website), [#61](https://github.com/ocular-motor-lab/OpenIris2/issues/61) (its first reader, a researcher using the app, is split in two)

## The decision

1. **Two guides, by who reads them.** The **recording guide** is for the person who runs sessions: the profile is a given, and the page says how to get from the start screen to a saved recording, how to calibrate, what to watch while it runs and what to do when something goes wrong. The **profile guide** is for the person who makes the profile: what a profile holds, making, saving and sharing one, the rig and the eye model, the data pipeline, the plugins and the system settings. The pages about scripts and the recording's files (read the data, script the engine, the clients) are a third group, and the reference a fourth.
2. **First version, from the app's code of 2026-11-30:** `record-a-session`, `calibrate` and `when-something-is-wrong` (recording); `profiles`, `rig-and-eye-model` and `data-pipeline` (profiles), in `docs/manual/user/`, with the app's screens as stills made by a recipe (`app-screens`) on the rendered eyes. The site's menu has them as *Recording guide*, *Profile guide*, *Scripts and data* and *Reference*.
3. **The profile's user doc** that [the ledger](../interfaces.md) said was not written is `profiles.md`; the profile file's own keys are still not written down (`file-formats.md` has no profile section).
4. **The app's screens are not promised** and each page says so; the pages use the app's words, so a change of a label is a change of a page (the check follows names, not labels).

## Not decided

Installing and the first run (0.6); one generated page for each step; the keys of the profile file; the SDK manual; a page with real cameras (the pictures are rendered eyes).

## Found while writing, for the app (not changed here)

- *Save as…* has no check for a name already taken and overwrites a profile of that name; *New* checks.
- The app's *Save* sends no description, so a profile's hand-written description is replaced by an empty one on the next save.
- The Rig drawing's tooltip says *y left, z up*; the settings' help says +y right, +z down.
- The note *Tracking: steps change when stopped* does not match the code, which lets steps change while tracking but not while recording or calibrating.
- The state *Calibrating* is never shown: during a calibration the pill reads *Tracking*.
- Closing the window while recording asks nothing about the recording; Enter or Space during a live recording stops tracking and the recording.
- UI-SPEC lists a *Copy* button on the start screen, *Follow eye*, and the "Needs DPI, which is off" line in amber: not built.
