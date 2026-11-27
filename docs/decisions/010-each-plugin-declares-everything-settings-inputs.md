# D10. Each plugin declares everything in one `declare()`

- **Date:** 2026-11-08
- **Who:** the PI

Each plugin declares everything (settings, inputs, outputs, models, events) in one `declare()`; that is its contract, with no separate registration. Plugins are declarative, with one optional panel of their own.
