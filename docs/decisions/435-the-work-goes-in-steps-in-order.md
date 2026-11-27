# D435. The work goes in steps, in order, each keeping the app working

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 9](../spec/ENGINE-SPEC.md#9-steps), [ENGINE-SPEC 3](../spec/ENGINE-SPEC.md#3-where-things-stand)

The engine design (ENGINE-SPEC, first draft of 2026-11-09, commit f724c73) set the work out as steps that each land on their own, keep the app working with its own engine (nothing changes for users until the remote client) and are checked with `ctest` and before/after screenshots. The draft listed them among its proposals to confirm (number 11: "the steps of [9](../spec/ENGINE-SPEC.md#9-steps), in that order"), and the PI confirmed the proposals the same day (0def1a6): the work goes in the order of the steps in [9](../spec/ENGINE-SPEC.md#9-steps).

**The steps as first drafted** were nine: 1 the engine object, 2 status and display, 3 the client (local only), 4 settings, 5 engine state, 6 history and long tasks, 7 samples in full and whole frames remotely, 8 the remote client, 9 "Later: choosing files on the engine's computer, several interfaces, WebSocket". The first answers (c55727c) changed the end of the list: step 6 became *History by output and long tasks*, step 9 *Downloads*, step 10 *Presenters*, step 11 *Later: WebSocket*; "steps 1 and 2 don't depend on the rest" became "steps 1, 2 and 9 don't depend on the rest; 9 helps experiment scripts at once". The answers also added two lines to the testing section (two interfaces at once; downloads).

**The starting point** the steps set out from was section 3 of the spec ("Where things stand"), checked against the code at commit 2691177 (the eye-image feed), before step 3. It stayed in the spec, "kept as it was", until 2026-11-26. It said:

**What the app reads directly.** `src/app/main.cpp` makes 118 calls on its `oi::Tracker`:

| Need | Calls | Remote today |
|---|---|---|
| Settings schema and values | `settings()` 40: `descriptors`, `snapshot`, `index_of` | `settings.get` (values only); `components.describe` lists components' settings without type or label, and no core settings (`recording.*`, `cameras.*`, `eyes.*`, `remote.*`, `ui.*`) |
| Edits | `set(…, ChangeOrigin::Ui)`, `begin_edit`, `end_edit`, `profile_value` (reset) | `settings.set` always counts as a remote change; no edit start and end, no reset target, no notification of changes |
| Plugins in use | `pipeline_config` 10, `analysis_config` 6, `calibration_config` 6, `calibration_list` 2 | `pipeline.list`, `analysis.list`, `calibration.list` |
| Calibration | `calibration_status` 4 | `calibration.status` |
| Profile state | `current_profile` 6, `profiles` 3, `unsaved_changes` 2, `load_profile` 2, `adjust_parameters` 4, `monitor_panels` 3, `set_monitor_panels` 3 | `profile.list`, `profile.load`; nothing for the current profile, unsaved changes, the Adjust list or the panels |
| Status | `stats` (each frame), `stats_json` | `status`, without `seekable`, `paused`, `position`, `frame_count`, `frameset_rate` and most recorder counters, so the playback bar can't work remotely |
| Source and cameras | `source()->cameras()` 3 (sensor size, rate, role), `eye_mapping` 2, `source_contract` | `source.describe`: names and what each camera sees |
| Recording | `record_outputs` 2, `produced_outputs`, `record_columns` | `recording.outputs` |
| Images | `latest_frames`, `latest_sample` 3 | eye images with their sample, at most 15 Hz; no whole frames |
| Overlays | `SampleBlock::read<…>`: pupil contour, glints, iris ellipse, eyelid and face outlines, view corners | samples carry columns, not shapes |
| History | `trace_since` 2 (10 s), `recent_events` 2 | live samples and events only, no backfill |
| Actions | `commands().invoke`, `available`, `stop` | the same commands |

**What the app knows from its own build.** 24 more calls go to the core without the Tracker, and
would answer for the wrong computer or build when the engine is elsewhere: the plugin registries
(`StageRegistry`, `FrameSetStageRegistry`, `CalibrationRegistry`, `AnalysisRegistry`: 9 calls),
`describe_components` and `component_kinds`, `OutputCatalog` and the output definitions compiled into the
app, `camera_views`, `video_files_supported`, `face_tracking_supported`, `find_sample_videos`,
`read_point`, `record_list_has`, and the latency test, `run_latency_simulation(Tracker&)`.

(The two other things section 3 said about that state are in [D447](447-an-engine-object-owns-the-tracker.md) (who owned what) and [D442](442-the-live-path-keeps-the-samples-frames.md) (the detail found on the way). The table is the spec's text of 2026-11-26, with the names the code has then; at the start `describe_components`, `component_kinds` and `components.describe` were `describe_plugins`, `plugin_kinds` and `plugins.describe`.)

**How the numbers went down.** The app's direct calls on the tracker: 118 at the start; 65 after step 3 (the client with commands, queries and the status; 736d154); 33 after step 4 (settings; 5351ce1); 5 after step 5 (engine state: only frames, traces and events were left, and no plugin registry; c06aaba); after step 6 (3f55af5) the app took frames, traces, events and the clock from the client too, so only the simulated latency test still reached into the tracker ([D444](444-the-latency-test-command-is-left-for-later.md)). Step 7 (samples in full and whole frames remotely, 67ef225) and step 8 (the remote client and `openiris2 --connect host:port`, 706fa00) landed the same day. Each step's commit records `ctest` passing (150 of 154 under -j8 for step 1, 180 of 184 for step 8; the three timing tests that fail under -j8 pass alone, and one test needs a webcam) and screenshots checked against the previous step's.

**The review of 2026-11-15** (2185a6e, "Docs reviewed against the code") rewrote the status: steps 1 to 8 built (the latency test's command left for later), steps 9 to 11 (downloads, presenters, WebSocket) not built; section 3 kept as the starting point, with the new paragraph of what the app still reads directly: since step 8 the app reads the tracker only for the simulated latency test, and still calls the core without the tracker in four places (to draw the steps' marks, `record_list_has`, and `describe_components` and `component_kinds` for `--describe`, which runs without an engine).

In the spec, section 3 now keeps only that current paragraph and the facts that were already true; the table of 118 calls and the rest are here.

The first draft's "Status" line said "draft, 2026-11-09. The decision in 12 is settled; everything else here is proposed, listed for confirmation in 13": the first decision ([D352](352-the-tracker-is-an-engine-library.md)), then the answers to the first nine open questions (c55727c), then the thirteen proposals confirmed (0def1a6) became the rows of the decisions table, 23 in all, which are now entries of this log.
