# D384. The Add card shows one kind at a time, with a search and one line per component

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 13.4](../spec/UI-SPEC.md#134-adding-to-the-data-pipeline), [UI-SPEC 13.5](../spec/UI-SPEC.md#135-what-the-core-needs)

Before 2026-11-14 there was one card, *Add a step*, which started with Sources and Sinks (mostly text, their buttons greyed: not built yet), then listed every component not in use with its whole description, five or six lines each: finding one meant scrolling through long descriptions, with sources and sinks mixed in with steps (the complaint of the PI's review of the Settings window). The new card takes in the backlog's *one add button per kind* (the PI, 2026-11-11: *Add source*, *Add tracking step*, *Add calibration*, *Add analysis step*, instead of one *Add a step* listing everything; with the plugin manager each lists only what's on), with a search and one line per component.

**One add button per kind:** **+ Source**, **+ Tracking step**, **+ Calibration**, **+ Analysis step**, **+ Sink**; each opens the card at its kind, and the segments at the top switch kinds. The draft put the buttons at the end of each band of the diagram; as built they are a row under the diagram, in the order the data goes, because the calibration and analysis bands are drawn only when they have a step, and a button must be there before the first one is added. With the Plugins tab ([PLUGINS-SPEC 21.5](../spec/PLUGINS-SPEC.md#215-the-plugins-tab)), each lists only plugins that are on.

**One line per component:** its name, its short line, and **Add**; clicking the row opens its whole description under it, one at a time. Search across every kind: every word, in the component's name, its short line, its description, and the names of what it reads and produces.

**The short line** is a third description beside the two of [PLUGINS-SPEC 11.2](../spec/PLUGINS-SPEC.md#112-two-levels-of-description): what the component gives, in at most 60 characters, declared with the others (`describe(name, summary, user, developer)`) and in `components.describe` as `summary`. It is *not* the first sentence of the user description, cut: those run long. The commit says: *"a short line per plugin (a new `summary` in every plugin's description, at most 60 characters)"*.

See also [D385](385-sources-and-sinks-are-add-card-segments.md) and [D375](375-settings-for-anyone-profiles-plugins-system.md). On 2026-11-24 the add buttons moved above the diagram ([D420](420-the-settings-view-is-gone-the.md)).
