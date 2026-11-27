# D11. Each plugin provides an overlay as drawing commands

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare)

Each plugin provides an overlay as drawing commands, made only when the interface draws. (Revised 2026-11-14: marks declared from its outputs, [10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare).)

From PLUGINS-SPEC 10: the overlay as marks declared from outputs was built 2026-11-14, from the PI's *"we need a way to declare overlays about the tracking itself"*; DPI's P1 and P4 were drawn nowhere before it. The section's earlier text had the overlay as a function that turns the plugin's latest outputs into drawing commands in image coordinates (lines, circles, polygons, points, text and a tinted pixel mask), called by the interface only when it draws, about 60 times a second, never per frame, the same commands drawing the Eyes view, the Cameras view and the thumbnails, with previews and overlays to share their primitives. The marks that replaced it are data, not code (`d.overlay(OverlayMark)`), drawn in the order the steps run, one over the other, read from the sample by the outputs' and fields' names, so the interface names no output and a remote one draws them too; the interface's own face, iris, eyelid and "not found" drawing went. First kinds: spot, cross, contour, ellipse, outline, square; declared for the pupil, the glints, DPI's hull ellipse and center and its P1 and P4, MediaPipe's face (outline with score, search square), its iris step's eyelids, iris and center, and SAM's iris and center. DPI's P1 and P4 settings were named apart at the same time (P1/P4 window radius, Smallest P1/P4, Largest P4). The eye mark's quotes are in [D235](235-the-eye-models-overlay-is-the.md).

From UI-SPEC 10 (the row of 2026-11-14, the PI): *each step declares its overlay*, marks from its outputs (spot, cross, contour, ellipse) drawn in the order the steps run, one over the other, so the interface no longer knows which outputs to draw; DPI's P1 and P4 show, labelled. The same row: a setting's preview, the other drawing, is drawn only while the setting is adjusted.
