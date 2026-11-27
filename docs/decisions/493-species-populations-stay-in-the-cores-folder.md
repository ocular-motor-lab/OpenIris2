# D493. The species' populations stay in the core's populations folder, not the plugin's

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [SPECIES-SPEC 1](../spec/SPECIES-SPEC.md#1-what-it-is), [SPECIES-SPEC 6](../spec/SPECIES-SPEC.md#6-what-has-to-change-in-the-core)
- **Was cited as:** SPECIES-SPEC 10 decision 7 (before the log)

Decision 7 of the PI's block of 2026-11-24 on the species page: **the file stays in the core's `populations/` folder.** The six species (rhesus macaque, common marmoset, domestic cat, mouse, ferret, rat) are one file, `populations/species.json`, beside the core's `eye-models.json` (the `human` and `le-grand` entries), not a file in the `other_eyes` plugin's own `populations/` folder.

Either place would have worked: the PI had wanted the eye model selector to read a database file shipped with OpenIris (*"the eye model selector should pull from an eye model database file shipped with openiris"*, [D271](271-the-eyes-priors-as-ratios-the.md)), so the loader was made to read every `populations/*.json` and every plugin's `populations/` folder too (2026-11-24), and either place would have worked. The core's folder was chosen so that the species are choosable in Settings, Eye model whether the plugin is on or off ([D495](495-other-eyes-plugin-is-off-by-default.md)): what the plugin adds is the profiles.

Related: [D418](418-settings-eye-model.md), whose selector lists the populations the program knows.
