# D232. Plugins and their components

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 18.1](../spec/PLUGINS-SPEC.md#181-the-words), [PLUGINS-SPEC 21.1](../spec/PLUGINS-SPEC.md#211-what-a-plugin-is)

**Plugins and their components** ([18.1](../spec/PLUGINS-SPEC.md#181-the-words), [21.1](../spec/PLUGINS-SPEC.md#211-what-a-plugin-is)): the PI: "A plugin contains a set of … not all are steps. there are also profiles". A **plugin** (`dpi`, `webcam`) is what's turned on or off; it gives **components** (sources, file readers, stages, calibrations, analysis, profiles), each with a kind; a **step** is a component in use in a profile; the core isn't a plugin but is listed first. Lists of components (docs/plugins.md, Plugins help) are grouped by plugin, the core first. The code, its commands and its files say the same (18.1): `components.describe`, `component` in profiles and calibration files (version 4, so version 3 doesn't load), `calibration.set {"steps"}`, the notice `steps`.
