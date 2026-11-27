# D50. Installed copies load plugins at run time

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 17.5](../spec/PLUGINS-SPEC.md#175-where-plugins-are-looked-for)

Installed copies load plugins at run time: the package carries its modules (`Contents/PlugIns` in the app), and a plugin can be added to the user's plugins folder without rebuilding ([17.5](../spec/PLUGINS-SPEC.md#175-where-plugins-are-looked-for)).
