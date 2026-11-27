# D116. The plugin interface favors performance: no stable binary interface

- **Date:** 2026-11-14
- **Who:** the PI, after talking with Ryan
- **Spec:** [PLUGINS-SPEC 22](../spec/PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2), [PLUGINS-SPEC 22.3](../spec/PLUGINS-SPEC.md#223-where-the-module-goes)
- **Was cited as:** PLUGINS-SPEC 22.9 decision 3 (before the log)

Decision 3 of the 2026-11-14 decisions of section 22 (commit f185e22, which recorded it in section 22 together with [D114](114-dpi-ships-with-openiris-2.md)), marked *still being thought about*: the plugin interface favors performance. A plugin uses the core's C++ classes directly and is rebuilt for each version of OpenIris 2's headers ([17.4](../spec/PLUGINS-SPEC.md#174-built-for-this-core-or-refused)), rather than going through a stable binary interface that would cost on every call. The PI's reason for accepting the rebuilds: with AI, updating a plugin to a new version of OpenIris 2 is a small job.
