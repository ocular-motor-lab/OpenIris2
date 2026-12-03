# D114. DPI ships with OpenIris 2, off at first, with its profiles in its own folder

- **Date:** 2026-11-14
- **Who:** the PI, after talking with Ryan
- **Spec:** [PLUGINS-SPEC 22.5](../spec/PLUGINS-SPEC.md#225-p4-in-the-core), [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins)
- **Was cited as:** PLUGINS-SPEC 22.9 decision 1 (before the log)

Decision 1 of the 2026-11-14 decisions of section 22, taken by the PI after talking with Ryan Ressmeyer, who would like DPI distributed with OpenIris 2 (commit f185e22, "DPI ships with OpenIris 2 again"): `plugins/dpi` ships with OpenIris 2, off at first ([D101](101-infrared-and-webcam-paths-at-first.md)), the one copy of its code, its profiles in its own `profiles/` folder ([D132](132-profiles-live-in-their-plugins.md)).

It reversed the decision of 2026-11-12 (then 22.9, decisions 1 to 3), which had moved DPI out: a new GitHub fork of Ryan's repository in `ocular-motor-lab` (`OpenIrisDPI`, public, as a fork of a public repository must be; the lab's earlier private copy, `OpenIrisPDPI`, stayed as it was), whose `openiris2/` folder got the current plugin as it was (not a fresh port of the C#), and OpenIris 2 dropping `plugins/dpi` entirely, with its profiles, tests and P4-SPEC. Back in OpenIris 2 on 2026-11-14: `plugins/dpi` as it was in the fork's `openiris2/`, a shipped plugin, off at first, with its three profiles as files in its own `profiles/` folder (not the core's) and its calibration's model as its own output, `dpi/model/gaze`; `gaze.dpi`'s test in `plugins/dpi/tests`; P4-SPEC back in `docs/spec`; the docs, READMEs and comments pointing to `plugins/dpi` again. The plugin kit and profiles from plugins stayed, as did the tests that had taken other plugins as their example of a plugin. Decided with it: [D115](115-dpi-credit-only.md) and [D116](116-plugin-interface-favors-performance.md).

Revised by [D597](597-p4-is-an-option-of-the-eye-model-its-stages-are-the-cores.md) (2026-12-03): P4 is the core's, no plugin; "DPI" names only profiles.
