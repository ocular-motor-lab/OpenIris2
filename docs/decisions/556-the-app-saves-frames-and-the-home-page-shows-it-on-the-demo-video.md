# D556. The app saves its own frames for the manual's movies, and the home page shows it on the demo video

- **Date:** 2026-11-30
- **Who:** the PI
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Follows:** [D555](555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md) (the website), [#61](https://github.com/ocular-motor-lab/OpenIris2/issues/61) (the media plan of 2026-11-28, option (b))

## The decision

1. **The app saves frames.** `OpenIris2 --smoke N --frames DIR` saves a picture of its window into the existing folder `DIR` (`frame_00000.ppm`, …) every 1/R s of the clock, R from `--frame-rate` (12), not before S seconds after tracking started, S from `--frames-from`; the other flags (`--profile`, `--view`, `--settings`, `--step`) open the screen first. `ffmpeg` makes the movie from the pictures. This is the option (b) the PI accepted on 2026-11-28 for the manual's media: the app's screens in motion, made by a recipe and not by hand.
2. **A recipe can run the app.** A recipe whose header says `# runs: app` is given the app's program instead of an engine's port (`scripts/manual.py media --app PATH`), and runs it in a home folder of its own, so it reads nothing of the person's.
3. **The home page shows the app, not a plot.** The movie `docs/manual/media/app-monitor.mp4` (6 s: the Monitor on the Demo video profile, with the eyelids and the iris pattern on each eye and the horizontal, vertical and torsion traces, over the stretch of the video where the head begins to roll and the torsion oscillates like a sine wave, with saccades before and in it: 8 s into the 40 s loop, chosen by the PI) replaces the synthetic gif and the trace there, which the PI found underwhelming; they stay on the manual's pages that need them.
4. **A short movie is kept like a gif:** an mp4 up to 1 MB (H.264, 1280 px wide, 12 a second) beside its recipe; a longer one stays outside the repository.
5. **The eyes in that movie are a real person's:** the demo video (the old OpenIris's sample videos, CC BY 4.0 by [D554](554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md)), shown because the PI asked. The manifest has a `people` column that says whose eyes each file shows; the others are synthetic.

## Considered and not taken

- **Drawing the overlays and traces in the recipe** from the engine's outputs (the Python client): a second drawing of what the app draws, which would drift from it.
- **A screen recording by hand:** not reproducible.
- **A gif:** not tried at this size; the mp4 is 500 kB.

## Not decided

Who is in the demo video and whether they agree to be shown (the PI's to confirm); where longer movies live; a recipe for each step's help page and for a calibration (the targets are a separate window, not in the app's pictures).
