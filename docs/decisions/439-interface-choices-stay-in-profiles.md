# D439. The interface's own choices (ui.*) stay in profiles for now

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [ENGINE-SPEC 5.5](../spec/ENGINE-SPEC.md#55-settings), [ENGINE-SPEC 13](../spec/ENGINE-SPEC.md#13-open-questions)

Question 2 of the engine design's first draft (f724c73): `ui.eye_order` is a setting so a profile keeps it, and remotely that needs `settings.declare`; or should the interface's choices be preferences of each computer, out of profiles? The PI's answer (c55727c, 2026-11-09): they stay in profiles for now, declared by the interface (`settings.declare`, under `ui.` only); whether they become each computer's preferences is to be revisited. It stays an open question, number 1 of [13](../spec/ENGINE-SPEC.md#13-open-questions): should they become preferences of each computer, so two interfaces on one engine can each show the eyes their own way?

The app declares `ui.eye_order` itself, through the client, since step 4 (5351ce1). Later interface choices were made the same way: `ui.overlays_hidden` and `ui.previews_pinned` ([D415](415-overlays-chosen-saved-with-the-profile.md)).
