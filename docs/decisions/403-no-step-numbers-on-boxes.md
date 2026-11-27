# D403. Boxes and cards of the Data pipeline carry no step numbers

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup)

The boxes of the Data pipeline and the cards of its steps carry no step numbers (a number for the position of a step in the order the engine runs them). The PI, 2026-11-19, on the numbers: *"don't know when I would use that"*. A step is named by its component's name, followed by the step's ID when it differs (a second copy: *(glints.blob-2)*). Written into the spec with the other changes of that day to the boxes: an eye step's count of images on its image input ([D355](355-calibration-gets-a-band-of-its.md)) and the models' own color ([D404](404-models-have-their-own-color.md)); it reached the spec in commit 3109253 (2026-11-20).
