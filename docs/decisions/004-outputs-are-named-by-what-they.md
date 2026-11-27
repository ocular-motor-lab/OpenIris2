# D4. Outputs are named by what they are, not by the plugin

- **Date:** 2026-11-08
- **Who:** the PI

Outputs are named by what they are, not by the plugin. Outputs, their fields, settings and plugins have a unique ID (stable, used by code, profiles, recordings) and a display name (for people). Output IDs are namespaced by type library (`oi/pupil`, `dpi/p4`), not by producer; an ID means one fixed list of fields and carries a hash of them.
