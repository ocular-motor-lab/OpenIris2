# D440. The engine resets settings, and interfaces can declare settings under ui. only

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 5.5](../spec/ENGINE-SPEC.md#55-settings)

Proposal 3 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): the engine resets settings (`settings.reset {path}`: back to the profile's value, or the default if the profile doesn't set it), and interfaces can declare settings under `ui.` only (`settings.declare`, for the interface's own choices, [D439](439-interface-choices-stay-in-profiles.md)). The engine decides what a reset goes back to, so every interface resets the same way; the app had kept the profile's values itself and reset by its own `reset_value`, which went. `profile.status` gives the values reset goes back to (the profile's, and the source's rig numbers), so a remote interface doesn't need the profile's file.

Built in step 4 (5351ce1, 2026-11-09): `settings.reset` (a base path resets both eyes), `settings.declare` (`ui.` only), `begin_edit` and `end_edit`, with the origin from the connection ([D438](438-a-connection-says-it-is-an-interface.md)). On 2026-11-14 a group's path resets all its parts as one change ([D381](381-settings-that-are-one-thing-are-groups.md)).
