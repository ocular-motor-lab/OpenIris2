# Varjo's profiles

Each file is a profile this plugin brings (PLUGINS-SPEC 22.4), listed under *Varjo headsets* on the
start screen.

- The head and Varjo's gaze come from the source itself (VARJO-SPEC 10): no whole-frame steps.
- The eye cameras give every 4th gray level, grainy (VARJO-SPEC 6): the pupil's threshold reads the
  image smoothed (pipeline.pupil.blur 4).
