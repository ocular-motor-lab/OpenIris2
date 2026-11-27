# D147. The iris is set in Calibrate, not in the Eyes tab

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.13 decision 1 (before the log)

Decision 1 of [8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), the answer to the draft's first question: where the iris's width is set. The options were a card *The subject* in Calibrate with a row in Calibrate by hand (recommended: it is needed when calibrating, beside the target screen's distance), or under each eye in the Eyes tab beside *Iris diameter* (the Eyes tab shows the settings that have something to draw while they change, and a true width has nothing to draw until there is a model), or only in Settings. Taken: Calibrate, and a row under each eye's numbers in Calibrate by hand; not the Eyes tab. Drafted as a card of its own, *The subject*; it became the first row of the *Models in effect* card when the PI said *"That screen is going to get crowded!"*.

Amended 2026-11-22 ([D245](245-the-iris-as-it-looks-in.md), [D248](248-no-typical-iris-setting-the-screen.md)): the typical width stopped being a setting, so there is no row in *Models in effect*; how the iris looks is found by the calibrations and set in Calibrate by hand, in pixels. Commit 8a46536 (2026-11-16) and 2bc0771 (the move into *Models in effect*).

From UI-SPEC 10 (the row of 2026-11-17): the decisions of 2026-11-16 ([D148](148-iris-width-locked-while-calibrated.md), [D150](150-no-iris-size-in-eyes-tab.md), [D153](153-the-iriss-true-width-is-set.md)) were built on 2026-11-17 (commit 018e159), after the PI looked for the slider in the app: *"where is the iris size slider at the end? I don't see it in the calibration. I thought we had agreed to have it there to edit it by hand."* In the interface the subject's iris width is the first row of *Models in effect* and a row under each eye's numbers in *Calibrate by hand*, locked while a model made with it is in effect; *Clear the calibration* sits beside *Save* and *Load*, and the Eyes tab's *Iris diameter* (`iris.manual`) went.

Revised by [D245](245-the-iris-as-it-looks-in.md). The *Iris width* row of *Models in effect* became *Typical iris*, never locked, and Calibrate by hand's typed width in mm went; the typical iris has no setting since [D248](248-no-typical-iris-setting-the-screen.md).
