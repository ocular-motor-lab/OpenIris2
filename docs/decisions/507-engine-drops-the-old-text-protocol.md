# D507. The engine drops the old OpenIris text protocol; a translator on the client side is a later, separate piece

- **Date:** 2026-11-26
- **Who:** the PI
- **Spec:** [SPEC 14.2](../spec/SPEC.md#142-protocols), [SPEC 21](../spec/SPEC.md#21-compatibility-and-code), [SPEC 5](../spec/SPEC.md#5-milestones-and-version-numbers), [ENGINE-SPEC 4](../spec/ENGINE-SPEC.md#4-the-shape), [ENGINE-SPEC 7.1](../spec/ENGINE-SPEC.md#71-the-engine-object)

**The question** ([#82](https://github.com/ocular-motor-lab/OpenIris2/issues/82), asked while planning the milestone *0.2: Interfaces frozen*): the old OpenIris's text protocol (TCP 9002, UDP 9003, the setting `remote.legacy`; SPEC 14.2 *Legacy adapter*) was built for scripts written for the old program, MATLAB's `OpenIris.OpenIrisClient` among them. Keep it as a frozen surface, or remove it before the freeze. Removing it after the freeze would be a break (from 0.2 a stable surface only grows), so the choice is made now.

**The decision** (the PI, 2026-11-26: *"ok to remove the openiris protocol, instead we can make a translator of protocols on the client side probably"*):

- The engine does not speak the old text protocol. `openiris2-serve` and the app open no port 9002 or 9003; the setting `remote.legacy`, the `LegacyServer`, the `ChannelOptions` fields for it (`legacy`, `legacy_tcp_port`, `legacy_udp_port`) and the *OpenIris protocol* endpoint are gone. The engine's channels are JSON-RPC over TCP, UDP push, shared memory and, as a separate program, LSL. Done in [#83](https://github.com/ocular-motor-lab/OpenIris2/issues/83).
- A translator for old scripts, a small program or a piece of a client library that speaks the old text commands to the script and JSON-RPC to the engine, is a backlog item ([#84](https://github.com/ocular-motor-lab/OpenIris2/issues/84)), only if a lab still needs it. It is not part of the engine, so not part of its interface. The old protocol's commands, their replies and the `GETDATA` layout (`Left.Pupil.Center.X`…) were copied into #84 before they left `docs/remote.md`.
- The old-protocol half of [#70](https://github.com/ocular-motor-lab/OpenIris2/issues/70) (a second engine cannot take port 9002) goes with it.

**What it was.** Seven commands, one per line (TCP) or per datagram (UDP): start and stop recording, set the session name, record an event, `GETDATA` and `WAITFORDATA` for the latest sample in the old program's JSON layout, and two that only answered (`CALIBRATION`, `TESEMPTY`). It had its own thread and a test with a socket; MATLAB's client was tried against it unchanged. It carried nothing the JSON-RPC channel, UDP push and shared memory do not: each command was one the registry has, and the data was the newest sample.

**What it changed.** SPEC 14.2 loses its *Legacy adapter* row; SPEC 21 says the engine does not speak the old protocol; principle 12 and the milestone 2 row no longer list it; ENGINE-SPEC's terms, diagram and 7.1 no longer name it; `docs/remote.md` and the MATLAB and top-level READMEs lose their sections. A saved profile that still sets `remote.legacy` loads with that one setting reported as unknown, as for any removed setting: nothing is converted. Compatibility with the old OpenIris's data files (a converter, *not built*) is a separate matter and stays in SPEC 21.
