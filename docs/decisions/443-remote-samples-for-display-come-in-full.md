# D443. Remote samples for display come in full, by the layout's field table

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 5.9](../spec/ENGINE-SPEC.md#59-overlays-samples-in-full), [ENGINE-SPEC 5.2](../spec/ENGINE-SPEC.md#52-change-notices)

Proposal 4 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): remote samples for display come in full, by the layout's field table, so the app reads them with the same code as local ones. Before, a remote client's samples carried columns, not shapes, so a remote interface could not draw the pupil contour, the glints, the eyelids and the other overlays that the app reads with `SampleBlock::read<…>()`. The client now rebuilds the same sample from `samples.layout` and the full sample (`{"info": …, "fields": …}`, the field table as float64, zstd, base64: the way shared memory does it), and the same drawing code works. A sample block is about 2 kB; at 15 Hz a full sample is a few tens of kB/s.

Built in step 7 (67ef225, 2026-11-09): `sample_codec` in the core (`describe_layout`, `layout_from_description`, `full_sample_json`, `sample_from_json`; `write_number` is `read_number`'s opposite; base64 moved from the server to the core); `samples.layout` as a query that the plugins notice makes stale; `cameras` and `sample: "full"` in the image subscription. A full sample also says its layout's generation, so a client knows when to fetch `samples.layout` again.

Two corrections of the draft came with the review of 2026-11-15 (2185a6e). The draft said an output whose definition the interface's build doesn't have is left out of the layout, not drawn and named in the Help; as built, one the build doesn't have is registered from `samples.layout`'s `definitions` and drawn, and only an ID this build defines with another hash is left out (the Help doesn't name them yet). And the draft's section on change notices said `outputs.describe` never changes while an engine runs; as built it isn't constant (a plugin turned on loads its module and its definitions, and a recording or calibration record brings the definitions it carries), the client doesn't fetch it again on `plugins.on`, and a remote interface gets what it needs to draw from `samples.layout`'s definitions.

Since 2026-11-14 which outputs to draw, and how, is what each step declares, not a list the app keeps ([D11](011-each-plugin-provides-an-overlay-as.md)).
