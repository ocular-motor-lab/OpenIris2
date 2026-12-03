# D578. The plugin help is the Plugins tab: no separate window

- **Date:** 2026-12-01
- **Who:** the PI
- **Spec:** [UI-SPEC 13.1](../spec/UI-SPEC.md#131-the-tabs), [PLUGINS-SPEC 21.5](../spec/PLUGINS-SPEC.md#215-the-plugins-tab)

The PI: "the plugin help from the menu should move to the plugin tab. There is plenty of room. Split
in two, then on the right you can have the components from that plugin exactly like in the help."

**Decided.** Settings · Plugins is split in three: the plugins on the left (the core, then shipped and added,
each with its switch), the chosen plugin's components in the middle (the PI, 2026-12-02: "a 3rd
column … would be better"), the page of what is chosen on the right; under 900 px wide the middle
column folds into the plugin's page. The page is what the Plugins help
window showed, drawn by the same code: a plugin's (now with what the tab's expandable row gave:
whether it loaded and why not, where from, version, the steps that use it), a component's, a kind's
and the overview. The **Plugins help…** window and its ☰ menu entry are gone; one place shows a
plugin.

- The links that opened a help page (*What's this?*, a step's *About this step*) open Settings at
  this tab on that page; the smoke flags `--help-window` and `--help-page` became one,
  `--plugin-page P`. No old form is kept.
- **About** and a kind's page have no plugin to belong to: *About plugins and components* is the
  first line of the list (and what opens), a kind's page is reached from a component's or the
  overview's *What's this?*, and no line is marked while it shows.
- **The core** is a line of the list without a switch: it is always on and has a page like a plugin.
- A plugin that is off keeps what it had: *Off on this computer* and its components by ID. Showing
  the help of unloaded plugins is not built (it would need a description file generated per plugin).
- The right side starts at its top when the choice changes; a plugin with many components scrolls.
- The help content stays one thing, `components.describe` (and the kinds and output definitions),
  whatever shows it, so a later website page can be made from it as well (not started).

Revises [D316](316-a-plugins-help-window-lists-every.md).
