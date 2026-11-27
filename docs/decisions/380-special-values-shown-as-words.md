# D380. A setting can name a special value, shown as words in place of the number

- **Date:** 2026-11-14
- **Who:** Claude, in the PI's review of the Settings window
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls)

A setting can name a value that means something special, shown as words in place of the number (`ParamDesc::named`): the rendered eyes' `threads` 0 is *All cores*. Before, the help said it, and the row showed 0. In `settings.describe` it is `"named": [{"value": 0, "words": "All cores"}]` ([13.5](../spec/UI-SPEC.md#135-what-the-core-needs)). A group can name a value too (an eye region with all parts 0 shows *Automatic*, a camera's ROI with all parts 0 *Whole sensor*; [D381](381-settings-that-are-one-thing-are-groups.md)); and the webcam's size no longer has a 0 standing for 1280 × 720 ([D383](383-the-webcams-size-is-what-to-ask-for.md)).

Made in the same round as the typed numbers ([D379](379-typed-numbers-and-sliders-with-minus-plus.md)) and part of [D375](375-settings-for-anyone-profiles-plugins-system.md).
