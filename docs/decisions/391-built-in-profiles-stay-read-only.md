# D391. Built-in profiles stay read-only, and closing Settings asks

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup)

**Built-in profiles stay read-only, and closing Settings asks** (the PI): Edit opens Settings on any profile; closing it with changes made while it was open asks Save (for a built-in one, Save as new profile, "…, mine" to start with), Keep unsaved or Cancel, as quitting does.

From UI-SPEC 4: the PI, 2026-11-16, on Edit: a built-in profile stays read-only, *"changing them should require saving a new one"*, so what changes is asked about when Settings closes: saved as a new profile, named after it ("…, mine") to start with. The same day, **when profiles are saved**: only when asked. New writes the copy at once; Save and Save as in Settings · Profile; and two questions: quitting with unsaved changes (Save, or Save as new profile for a built-in one; Quit without saving; Cancel) and closing Settings with changes made while it was open (Save; **Keep unsaved**, which closes Settings, leaves the changes in use and makes quitting ask again; Cancel, back to Settings). Changes from before Settings opened (the subject parameters in Eyes) don't ask by themselves.

Related: [D327](327-quitting-with-changes-not-saved-in.md) (quitting asks to save the profile's changes; closing Settings now asks the same).
