# D61. Steps and connections, no slots

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 18](../spec/PLUGINS-SPEC.md#18-steps-and-connections)

**Steps and connections, no slots** ([18](../spec/PLUGINS-SPEC.md#18-steps-and-connections)): a profile's pipeline is lists of steps (frame set, eye, calibration, analysis), any number, a frame-set or eye plugin usable twice (`glints.blob-2`). Several steps may produce the same output. Each input is connected to a step that produces an output with its ID (by default the first in the profile), saved in the profile; the order follows from the connections, loops refused. A step's own settings are named after it (`pipeline.<step>.`); shared ones (the pupil and glint thresholds) keep theirs.

From PLUGINS-SPEC 18.2, 18.6 and the draft's status line (recovered from the spec as proposed on 2026-11-10, commit f022c80; the 2026-11-18 rewrite of the spec kept only what steps and connections give, not why the slots went):

The draft replaced the fixed slots of SPEC 11.1 (one stage per seat in an eye's order: rough pupil, eyelids, glints, pupil, iris, torsion, extras), the slot parts of 4.2, 5 and 6, the rule that only one plugin may provide an output (3.4), and output definitions compiled into the core (17.1). The slots had been chosen before plugins declared what they read and produce, so that "dependencies follow from position". Every plugin now declared its inputs and outputs (2), and the seats added rules of their own that got in the way:

- A seat the plugin's author picks, not what it produces. P1 sat in the glints seat and "Add a step" offered empty seats only, so with the blob finder in use P1 couldn't be found (2026-11-10). P4 sat in "Extras", and its card was titled "Extra measures".
- One plugin per seat, the extras' too: P4 and another extra measure couldn't both be chosen.
- Seats didn't describe plugins that do several things: the webcam iris stage sat in the iris seat and also gives the pupil center and the eyelids.
- Each new kind of image needed its own seats: retinal frames would need another fixed list (SPEC 22.4).

And one producer per output forbade useful setups: the blob finder's glints for the eye model next to P1 for DPI, two pupil finders compared on the same frames, a filtered eye image next to the camera's. SPEC 2's principle 7 ("simple over general") still holds at run time: the live path runs a fixed list of steps, worked out when the pipeline changes. Section 12 (prior art) had listed the fixed slots, instead of a general graph, as specific to OpenIris 2 for being understandable at a glance, with no tangled graphs.

OpenIris 2 was still being built, so nothing older was converted: profiles and recordings saved before this change were test data ([D63](063-no-backward-compatibility.md)).

From UI-SPEC 4: a step's card (2026-11-10) has its name (the component's, followed by the step's ID when they differ, as for a second copy: *(glints.blob-2)*) and what it does; **Component**, a menu when another component of the same kind produces some of the same outputs (`pipeline.replace`; component IDs only on hover); **Inputs** (`pipeline.connect`); **Read by**; then its settings. **About this step** (2026-11-09), collapsed at first: open, a box that scrolls past a height, with the component's kind (and *What's this?*, its page in Plugins help), what it reads and produces (an output opens its definition) and how it works.

From UI-SPEC 10 (2026-11-10, the Data pipeline's side of it): the diagram shows steps and connections ([PLUGINS-SPEC 18](../spec/PLUGINS-SPEC.md#18-steps-and-connections)): the boxes are steps, in the order they run, and the lines are the connections. A step's card has its **Plugin** (*Component* since 2026-11-21, [D232](232-plugins-and-their-components.md)), its **Inputs**, **Read by** and **Remove this step**. **Add a step** lists every plugin not in use, so P1 can be added next to the blob finder. Slots and their titles are gone from the interface too. (*Add a step* became the Add card by kind on 2026-11-14: [D384](384-the-add-card-by-kind-with-a-search.md), [13.4](../spec/UI-SPEC.md#134-adding-to-the-data-pipeline).)
