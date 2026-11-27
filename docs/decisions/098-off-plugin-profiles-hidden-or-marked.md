# D98. A profile that uses an off plugin: built-in ones hidden, the user's marked

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.4](../spec/PLUGINS-SPEC.md#214-where-an-off-plugin-goes)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 3 (before the log)

Decision 3 of the 2026-11-11 decisions of section 21. The draft proposed hiding the built-in profiles and marking the user's own, offering to turn the plugin on (21.4), and named the alternative: refusing to load them with a message, as for a plugin that's missing ([17.7](../spec/PLUGINS-SPEC.md#177-when-a-plugin-is-missing)). Decided as proposed: a built-in profile that needs an off plugin isn't listed; the user's own is listed, marked with what it needs ("(needs DPI)"), and choosing it offers to turn that on. A step in a profile whose plugin isn't here at all is a different case, decided on 2026-11-17 ([D176](176-a-profile-with-a-step-whose.md)).
