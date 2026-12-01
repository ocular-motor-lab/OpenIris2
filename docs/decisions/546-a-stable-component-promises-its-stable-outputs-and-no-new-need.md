# D546. A stable component promises the stable outputs it gives and that it will need nothing new; it may require only stable outputs; pupil, glints and torsion are promoted for 0.2, after the renames

- **Date:** 2026-11-29
- **Who:** the PI (#62, the two questions [D545](545-every-id-has-three-parts-who-family-what.md) left open)
- **Spec:** [interfaces.md](../interfaces.md#the-rules), [PLUGINS-SPEC 25.8](../spec/PLUGINS-SPEC.md#258-not-built-and-open)
- **Follows:** [D545](545-every-id-has-three-parts-who-family-what.md)
- **Revised by:** [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) (point 5 and the table: the gaze calibration is one component)
- **Build:** [#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115), its fifth part: **built** 2026-11-30 on the branch `claude/nifty-visvesvaraya-e8516c`: the promise, the refusal and the marks of the three stages and the two outputs (`2ff3a3ef`), and the mark of the eye model's calibration (`71ecf89c`). **Not built:** the regression's mark, which waits for an answer (*Settled when part 5 was built*, point 7).

## The question

A stable component promises today its ID, its kind and every output it reads and gives (`component_items` in `src/remote/interfaces.cpp`, the facts `reads` and `provides`). Read from the engine on 2026-11-29:

- **No core component could be promoted** without promising outputs that are still changing. `pupil.centroid` gives two stable outputs of five, requires `image` (`proposed`) and reads eight optional inputs, none of them stable; `glints.blob` gives one stable output and requires `image`.
- **The rule is the wrong way round for inputs.** It forbids a component ever to stop reading an optional input, which harms nobody, and lets it come to require a new one, which is what stops an old profile from loading.

## The decision

1. **A stable component promises** its ID, its kind and its family; each **stable** output it gives, a list that grows as outputs are promoted (it never stops giving one); and that it will never **require** an input it did not require when it was promoted. That is what keeps a profile loading and its columns appearing. What it reads optionally is not promised.
2. **A stable component may require only stable outputs.** The check refuses the mark otherwise, so the IDs a profile's connections name cannot change under it.
3. **In the facts** (`docs/interfaces/promised.txt`): `component <ID>`, its `kind`, its `family`, `provides <output>` for each stable output it gives, which only grow as every fact does, and `requires <output>` for each input it requires, which go the other way: the engine may come to have fewer than the file, never more. An optional input has no fact.
4. **Promoted for 0.2:** `oi.pupil.centroid`, `oi.glints.blob` and `oi.torsion.iris` (the PI: *"pupil glits gaze and torsion"*). With them, the two outputs they require or would promise that are not stable yet: the eye's image (`image`, to be `oi/image/eye`) and `oi/torsion/angle`. Each output's promotion is its own review of its fields, units and signs, as the earlier batches were ([D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md), [D533](533-the-iris-center-is-promoted-alone-the-iris-size-is-the-models.md)); for these two it is [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md).
5. **The gaze pair** (`oi.gaze.estimator`, `oi.gaze.model_fit`) is promoted when the eye model's definition (`oi/model/eye`, to be `oi/eye/model`), which the estimator requires, is ready to be promised. That is not tied to 0.2. *Since [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) it is one component, the gaze calibration `oi.gaze.eye_model` (`oi.gaze.model_fit` until the rename is built): it promises the stable outputs its every-frame part gives.*
6. **Nothing is marked stable under an old name.** The families, the check and the renames of D545 are built before 0.2 is tagged, and a component is promoted with its new ID.
7. **`dpi.center` stays for now and gets no new name.** The PI: *"dpi eye center will disappear, why does it exist? just for the slip, right?"* It does: it gives `oi/eye/center` from P1 and P4, which nothing else gives and only `head.slip` reads, optionally. Whether that output and the slip's input go with it is decided when it goes; if it is still there when the renames are built, it is named then. Later the same day the PI chose that name: `dpi.eye.center`, until it goes.

| Component | Stable outputs it gives | Requires | Before it is marked stable |
|---|---|---|---|
| `oi.pupil.centroid` | `oi/pupil/center`, `oi/pupil/size` | `oi/image/eye` | the renames; `oi/image/eye` promoted |
| `oi.glints.blob` | `oi/glints` | `oi/image/eye` | the renames; `oi/image/eye` promoted |
| `oi.torsion.iris` | `oi/torsion/angle`, once it is promoted | `oi/image/eye`, `oi/pupil/center` | the renames; `oi/image/eye` and `oi/torsion/angle` promoted |
| `oi.gaze.eye_model` (one component, [D553](553-a-calibration-is-one-component-the-split-is-dropped.md); `oi.gaze.model_fit` until the rename is built) | `oi/eye/angles`, `oi/eye/orientation`, `oi/gaze/conjugate_angles`, `oi/gaze/vergence` | `oi/pupil/center` | the rename; `oi/eye/model`, which it makes, promoted |

The other core components stay `changing`: what they give is (`oi.head.*`, `oi.eyelids.edges`, `oi.pupil_approx.blob`, `oi.head.reference_fit`).

## For the regression's decision

`oi/gaze/screen_point`, a stable output, is given in the core only by `gaze.pupil`, which the PI expects to go (D545), and `oi/gaze/conjugate_screen_point` only by it and by `gaze.embedding`; the eye model's calibration gives neither. An output's promise does not say that a build gives it ([interfaces.md](../interfaces.md)), so nothing is broken, but without the regression the core would give no point on the screen.

## Not taken

- *Everything it reads and gives,* as today: no component could be promoted while one of its outputs is changing, and none could ever stop reading an optional input.
- *Only the stable outputs it gives,* nothing about inputs: simpler, but a later version could require a new input and an old profile would stop loading.
- *A stable component requiring a changing output, by name:* renaming or redefining that output would break the component's promise.
- *Promoting now and renaming before the tag:* the promised list edited by hand twice.
- *No component stable in 0.2.*
- *Removing `oi/eye/center` and the slip's input now:* not yet.

## Settled when part 5 was built

2026-11-30 ([#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115), its fifth part). [interfaces.md](../interfaces.md) and [PLUGINS-SPEC 25.8](../spec/PLUGINS-SPEC.md#258-not-built-and-open) state them as the design.

1. **What each component gives and requires was read from the engine before its mark.** For the three stages it is what the table says. The pupil's step reads the eyelids of the frame before, which is an input it can use, not one it requires. The eye model's calibration requires `oi/pupil/center` and gives six stable outputs: `oi/eye/angles`, `oi/eye/orientation`, `oi/gaze/screen_point`, `oi/gaze/conjugate_angles`, `oi/gaze/conjugate_screen_point` and `oi/gaze/vergence` (the two points on the screen since [#117](https://github.com/ocular-motor-lab/OpenIris2/issues/117)).
2. **The refusal is made when a component registers,** with the other refusals of the check ([PLUGINS-SPEC 25.7](../spec/PLUGINS-SPEC.md#257-the-check), now its point 9): a component marked stable that requires an output whose definition is not stable is not registered, and the reason names both. One test holds it for every component of a build.
3. **A new need is a break of its own kind.** The comparison of `docs/interfaces/promised.txt` with the engine gives three lists: what is promised and gone, what is new, and an input that a component already in the file has come to require. A `requires` line that the engine no longer has is no break, and stays in the file. The update run records a component's needs with the component, when the file does not have it yet, and never after.
4. **A component's mark is the component's alone: a choice of the build, for the PI to confirm at the merge.** Until this build `Declarations::mark` also marked every setting under the component's address, which would have promised 19 settings with the three stages, none of them reviewed and none in point 1's list:
   - `pipeline.pupil.centroid.` (8): `edge_tolerance`, `angles`, `harmonics`, `harmonics_spread`, `harmonics_decay`, `use_lids`, `lid_margin`, `glint_level`;
   - `pipeline.glints.blob.` (7): `blur`, `min_diameter`, `max_diameter`, `max_count`, `pick`, `search`, `search_radius`;
   - `pipeline.torsion.iris.` (4): `rings`, `step`, `max_torsion`, `min_quality`.

   The session that briefed the build answered that the mark does not reach them: point 1 names no setting, and what was not reviewed stays changing. So the mark no longer reaches a component's settings, which stay changing until each is promoted by its own address (`Settings::mark`). The same holds for a calibration: none of its settings is marked beyond the five of its target grid, which were promised already ([D538](538-standard-settings-the-core-declares-what-components-share.md)). No setting lost a mark: no component was marked before, so none of the 89 stable settings owed its mark to one. The other reading, the settings promised with their components, is one line of code and an update run away.
5. **A calibration is promised as a stage is,** and nothing was built for its kind: the mark, the facts and the refusal go through the same code for every kind of step. A calibration has what a stage has not, its procedures, each with a list of what it needs, written for the help. The promise and the refusal read the component's own inputs, which decide whether a profile loads, and not those lists. The eye model's *From eye movements* lists `oi/pupil/ellipse` as needed, a proposed output that the component itself can use. Nothing was changed for it: whether a procedure of a stable calibration may need a changing output is not decided here.
6. **A mark is kept to the core's component by where it is set.** The eye model's calibration marks itself only when it has no plugin's signal: with one it is the plugin's component (`dpi.gaze.eye_model`), which requires what the signal reads (`dpi/p4`, a draft, so the rule would refuse it the mark). A test holds that no plugin's component is stable.
7. **The regression's mark is not built yet.** The engine lists one stable output more for `oi.gaze.regression` than was read when its promotion was decided: `oi/gaze/vergence`, which comes with both eyes' angles and point from the code it shares with the eye model's calibration. It requires `oi/pupil/center` alone. Reported to the session that briefed the build, and not marked until it answers.
