# Varjo's profiles

Each file is a profile this plugin brings (PLUGINS-SPEC 22.4), listed under *Varjo headsets* on the
start screen.

- The head and Varjo's gaze come from the source itself (VARJO-SPEC 10): no whole-frame steps.
- The eye cameras give every 4th gray level, grainy (VARJO-SPEC 6): the pupil's threshold reads the
  image smoothed (pipeline.pupil.blur 4).
- "Varjo headset", set on an XR-4 (2026-11-20, one subject, a 5 s recording):
  - Each eye's region (`eyes.left.*`, `eyes.right.*`) leaves out the headset's own lens housing,
    black in both lower corners of each eye camera's image and fixed there whoever wears it: searched
    whole, the pupil's first pass took it, the widest dark blob (since D605 a blob the region's edge
    cuts off is not taken, so a whole-frame search at 45 finds the pupil too).
  - The pupil's threshold, 30: a dark iris is below the default (60), the whole iris then taken for
    the pupil (170 to 220 px across; the pupil is about 65). At 25 the pupil breaks up around its
    glints. A lighter iris leaves more room; a darker one may need it lower.
