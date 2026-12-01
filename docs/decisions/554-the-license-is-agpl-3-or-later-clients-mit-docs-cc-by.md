# D554. The license is AGPL-3.0-or-later; MIT for the clients; CC BY 4.0 for the documentation and the sample videos

- **Date:** 2026-11-30
- **Who:** the PI
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology), [SPEC 23.1](../spec/SPEC.md#231-in-this-specification) (3), [PLUGINS-SPEC 22.8](../spec/PLUGINS-SPEC.md#228-open-questions) (3)
- **Follows:** [D115](115-dpi-credit-only.md) (DPI credited)

## The decision

1. **AGPL-3.0-or-later** for the core, the app, the tools, the plugins (DPI included), the SDK headers and plugin kit, and the eye-model database (`populations/`): `LICENSE` at the root. A plugin that links the core is covered by it; there is no plugin exception.
2. **MIT** for the clients (`clients/`: Python, MATLAB, the C header, the web client): `clients/LICENSE`. `clients/web/vendor` keeps fzstd's own MIT license.
3. **CC BY 4.0** for the documentation (`docs/LICENSE`; the code examples in the manual are MIT) and for the sample videos (`sample-videos/LICENSE`).
4. **The models keep their own licenses,** each in its folder.
5. **A citation request:** `CITATION.cff` names the 2024 ETRA paper of OpenIris, until OpenIris 2 has its own.
6. **Contributors:** a CLA or a copyright assignment, which does not exist yet; no outside code until it does (`CONTRIBUTING.md`).
7. **The packages** carry `LICENSE` in their `licenses/openiris2` folder (`cmake/Package.cmake`).

A project decision, not legal advice.
