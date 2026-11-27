# D49. A module is refused unless it was built for the same plugin API

- **Date:** 2026-11-10
- **Who:** the PI

A module is refused unless it was built for the same plugin API, the same core headers (a fingerprint) and the same compiler; the reason goes to the log and `plugins.describe`.
