# D438. A connection says it is an interface, and its setting changes count as the interface's

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 5.3](../spec/ENGINE-SPEC.md#53-hello-and-what-the-engine-is), [ENGINE-SPEC 5.5](../spec/ENGINE-SPEC.md#55-settings)

Proposal 2 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): a connection says it is an interface in `remote.hello` (`{"client": "openiris2", "version": "…", "role": "interface"}`), and its setting changes then count as the interface's (`ChangeOrigin::Ui`), not as remote ones. Before, `settings.set` over JSON-RPC always counted as a remote change, so a remote interface's changes could not be told from a script's. With the role, the change's origin is the connection's role, an interface's changes are logged only while recording, other programs' as remote changes, and the `settings` notifications say the origin and the client, so each interface sees what the others do ([7.6](../spec/ENGINE-SPEC.md#76-several-interfaces)).

Built in step 4 (5351ce1, 2026-11-09), with `CommandRegistry::caller()` (who runs a command: the interface or a program, and which connection). As built, the reply has `protocol`, `openiris`, `host`, `system`, `now`, the connection's `client` number and its `role`; the app sends no `version` and doesn't check the protocol's (not built; [8](../spec/ENGINE-SPEC.md#8-versions-and-compatibility)).
