# D477. The rendered eyes' simple model: the same eyes, rigs and truth as flat shapes

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [RENDERED-EYE-SPEC 12](../spec/RENDERED-EYE-SPEC.md#12-the-simple-model), [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)

To estimate the compute of the five cameras at 500 Hz, with the rig window's previews, the PI asked on 2026-11-16 for a cheaper rendering of the same eyes: *"the simple could be a bit more complex with just an assumption of things falling in a sphere that rotates"*. It is the first step to one synthetic source with a model to choose ([D154](154-rendered-eyes-in-the-core.md); PLUGINS-SPEC 21.2).

Commit 29e27fd ("The rendered eyes' simple model: the same eyes, rigs and truth as flat shapes"): `source.rendered.model` is `ray traced` or `simple`. The simple model projects the lids' margins (per column), the globe, the limbus and the real pupil (conics, straight, no cornea), fills them with flat levels from the scene's lights, puts P1 to P4 where the Purkinje solver does, then the same exposure and noise; each camera on its own thread. Its truth's pupil is the straight projection. Also added: the profile "Simple synthetic eyes, five cameras, 500 Hz", `openiris2-bench --profile`, `openiris2-render --model`.

What it measured: 0.25 to 0.56 ms a frame on one core (five cameras at 500 Hz, about one core at 720 x 450); every rig's views within 0.17 px of the truth. Live it drew about 495 frame sets a second; tracking the six views kept 193 (4.1 ms a frame set, the close-ups' pupil step): what held 500 Hz back. The spec's status line read "2026-11-16 ... Built."
