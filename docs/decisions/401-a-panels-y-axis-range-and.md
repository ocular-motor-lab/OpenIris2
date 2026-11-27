# D401. A panel's y axis: Range and Zero

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels)

**A panel's y axis: Range and Zero** (the PI): small toggles by its arrows; a fixed range follows the data's median unless Zero is fixed too, with − and + to zoom; saved with the profile.

From UI-SPEC 6.1: the PI, 2026-11-17: *"two checks actually, one to fix the range, one to fix the zero. Often is nice to have fixed range but zero that moves with the mean/median of the data"*. **Range**: the span shown when it was turned on stays, its middle following the median of the data in view (a trace that drifts stays in the panel, at the same scale), with **−** and **+** beside it to zoom in and out (×1.5). **Zero**: the middle shown when it was turned on stays, the span fitting the data around it. Both: fixed limits; neither: the axis fits the data. Saved with the profile (`monitor.panels` axes) and gone with the panel.
