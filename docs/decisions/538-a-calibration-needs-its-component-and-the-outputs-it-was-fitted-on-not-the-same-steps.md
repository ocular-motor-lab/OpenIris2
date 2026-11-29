# D538. A calibration loads when the pipeline can use it: the component that made it is there, and the outputs it was fitted on are given; which steps give them, and a changed definition, are notes

- **Date:** 2026-11-29
- **Who:** the PI (#99, in a conversation about the pupil's lids: "Loading a calibration loads a model. The question is if it is usable by the current pipeline. So it only needs to match the calibration component that made it?"; "ok")
- **Spec:** [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record), [PLUGINS-SPEC 3.5](../spec/PLUGINS-SPEC.md#35-small-outputs-facets)
- **Revises:** [D145](145-saved-calibrations-match-the-steps-in-use.md), [D192](192-a-calibration-files-steps-only-those.md)
- **Status:** built (#99). The first version refused on a changed hash and refused every built-in profile's sample calibration, so the hash became a note.

**What was checked** (D145, D192): a record was loaded as it was only when the steps that fed what its calibration read were the same components in the same order as those in use; otherwise the person chose (*Use its steps*, *Load anyway*, *Cancel*). The pupil step's new optional reading of the eyelids' outline made the eyelids step one of those steps, which the rule of 2026-11-19 (a step it never read from makes no difference) had not meant.

**The question the PI put:** what is being measured? Loading a calibration loads a model; the question is whether the current pipeline can use it. That needs two things, and nothing about which step makes the inputs: an output's definition is the contract (PLUGINS-SPEC 3.5: producers and consumers refer to it by its ID, never to each other), and how well another step measures it is the model's own error and drift checks' to say.

**The decision:**

1. **Problems** (`calibration.check`'s `problems`; loading is refused and says them):
   - the component that made each of the record's models, and every run's, is not in the calibration in use (a model's `by` starts with it): there is nothing to apply the model;
   - an input a run kept (its ID, as the run stores it) is given by no step in use.
2. **A note, not a problem** (`differences`; loading answers it as `note` and logs it): the steps that fed what the calibration read are not the same components in the same order as those in use (the same outputs from other steps are the same outputs); and an input defined differently since the run (the hash of its definition, as the run stores it). The hash is a note and not a problem because any field added to a stable output changes it, and the profiles' own sample calibrations (`sample-videos/Jorge*.json`) were fitted on definitions that have since grown: every one of their inputs differs, and the models, made by hand, are as good as they were.
3. **`"pipeline": "use"`** changes to the record's own steps and calibration first (not while tracking), and what is asked is then that pipeline; the only other value, `"keep"`, is gone: the steps in use are the default. The app and the web client ask only when it can't be used, with *Use its steps* or *Cancel*.
4. **A profile's calibration files** load with the steps in use; one that can't be used is said (the profile's problems), one fitted with other steps is logged.

**Not decided here:** whether a recorded run's inputs should also carry the settings that change what an output means (a threshold). The record keeps the steps it was made with, as information.
