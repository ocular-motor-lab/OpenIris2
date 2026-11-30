# D549. A step's overlay can have layers, each its own check in the Overlays list: the pupil's fitted shape apart from its outline

- **Date:** 2026-11-29
- **Who:** the PI (#99, looking at the fitted shape in the demo video: "I want two overlays, one for the contour like we had before, one for the pupil fitting, right now I can only check one at a time"; "I would like two checkboxes")
- **Spec:** [UI-SPEC 8.2](../spec/UI-SPEC.md#82-subject-parameters), [PLUGINS-SPEC 10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare)
- **Status:** built (#99)

**What was wrong.** The Overlays list had one check for each step (D415): a step's marks were all shown or all hidden. The pupil step has three (the contour's dots, the fitted shape's curve, the center's cross), so the fit could not be compared with the contour it was fitted to, one on, the other off.

**The decision.**

1. An overlay mark can name a **`layer`** (`OverlayMark::layer`, `layer` in `components.describe`'s `overlay`: a short lower-case name with no comma or slash). A step's marks with the same layer are one check, `<step name>: <layer>`; the marks with none are the step's own, as before (and a step all of whose marks have a layer has no check of its own).
2. `ui.overlays_hidden` holds `<step ID>` for the step's own marks and `<step ID>/<layer>` for a layer, so a profile that hid a step's overlay still hides what it hid. Every layer is drawn unless hidden, as every step is.
3. The pupil step: the contour and the center's cross are its own; the fitted shape is the layer *fitted shape*. The app and the web client both make the checks from the declarations; neither names a step.
4. The fitted shape's curve is drawn thicker (2.5 px with a 5 px shadow) than an outline: it lies on the contour's dots.

**Not decided here:** layers for the other steps' marks (the eye model's parts, the glints' places), where one check for the step is what has been asked for.
