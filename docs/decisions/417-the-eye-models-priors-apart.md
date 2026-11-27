# D417. The eye model's priors apart, as widths, in a titled block

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [UI-SPEC 13.2](../spec/UI-SPEC.md#132-the-settings-view), [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

**The eye model's priors apart** ([13.2](../spec/UI-SPEC.md#132-the-settings-view); the PI: *"let's separate those a bit"*, *"they are weird numbers, I don't understand"*): the six `prior.*` settings were rows named *Depth*, *Size*, *Kappa*, *Iris* among the run's settings, read as the eye's own values; they're widths, how far the fit may move each from where it starts (the rig's distances, a typical eye: 10.4 mm, 5° nasal; 0 holds it). A step's settings two or more in a folder of their own are a block under the step's, titled after the folder, saying what they are (`ComponentDeclaration::setting_folders`, the catalog's `setting_folders`, in the Settings view and the step's card); their help says "how far the fit may move…, ±". *(Superseded the same day: the six `prior.*` settings are gone, the population and the rig's head tolerance give the priors, PLUGINS-SPEC 8.5.3; the folder block stays for any step that declares a folder.)*

Revised by [D271](271-the-eyes-priors-as-ratios-the.md) (the six `prior.*` settings are gone, the population and the rig's head tolerance give the priors, PLUGINS-SPEC 8.5.3; the folder block stays for any step that declares a folder).
