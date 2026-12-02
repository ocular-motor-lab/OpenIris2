# D582: The camera card reads as a sentence and one table; Center eyes is one button

2026-12-01. The PI, on a screenshot of six camera cards: *"this is madness, hahaha. A few improvements. 1. Mirror could be inlined with camera x sees eye mirrored/directly. 2. Move and ROI could combine in a row. 3. Rotation should move up. 4. The indentation of things is odd in general. 5. Not sure we need exposure. Most often it is just as much as we can. Maybe combine it with gain somehow?"* And: *"the center eyes for cameras should be one single button to center both at the same time."*

**Found.** The card under each image was four tables with four different label widths (0.2, 0.3 and bare text rows), which is the odd indentation; Mirror a check box between Move and Rotation; Move on one row and the ROI's numbers on another. Exposure already has the automatic value the PI wants where a source can do it: Spinnaker declares 0, *as long as the frame rate allows*, as its default. The synthetic and rendered cameras declare 0.02 to 20 ms with no automatic value, and the webcam source declares no exposure or gain, so it has no such row. `camera.center_roi` took one camera and centered on the first view's eye (a camera that was an eye's second view fell to the left eye).

**Decided** (the PI chose the two options marked, 2026-12-01):
- **A sentence:** *Camera N sees [left eye] [directly]*. The second word is a drop-down of the words the mirror setting declares: a new `ParamDesc::words` (a Bool's false word and true word; the rig's mirror says *directly* and *through a mirror*, the phrase PLUGINS-SPEC 8.14 uses). A Bool with `with_image` and `words` joins the sentence; in every other table a Bool with `words` is the same drop-down instead of a check box. No path is named in the app: the rule is the declaration.
- **One table, one column of labels** (fixed width) for rotation, ROI and the numbers. Rotation moves to the top: a `turns` choice goes first, then the ROI, then the numbers.
- **Move and ROI one block:** the rectangle's numbers on one line, under them the arrows, the step and Full sensor. At a third of the window the arrows and four numbers do not fit side by side, so it is one labelled block of two lines, not one line.
- **Exposure and gain one row, side by side (chosen)**, each slider with its units in it; the *applied* line stays under the row. Not taken: an Auto/Manual switch. Where a source declares an automatic exposure it reads in words in the slider already; a switch would have meant a mode that only some cameras have, and the same rule for all is simpler.
- **One Center eyes button at the top of the Cameras tab (chosen; Full sensor stays per camera)**, replacing the one per camera. `camera.center_roi` without `camera` centers every camera and answers per camera: done (the new ROI), left out (no single eye, ROI can't move: nothing said), or an error (rotated, eye not found: named in a notice). One camera's failure does not stop the others. With `camera` it is the old command. The eye a camera is centered on is its first view's eye whichever camera it is.

Also (the PI, later the same day): the *Camera ROI* chip on the image is gone (the outline stays); an eye's name chip sits just outside its region (above, else below) when the region is smaller than about 1.6 chips wide or 3 high, inside otherwise.

The PI answered the two questions in the session (exposure and gain on one row; Center eyes only, Full sensor per camera); the card's other choices (two-line ROI block, label column 7.5 em, "through a mirror" as the word) are the session's, for the PI to change.

Not built: a Full sensors button for all; Center eyes for a camera that sees both eyes (it has no one eye to center on).

Changes UI-SPEC 5.2.
