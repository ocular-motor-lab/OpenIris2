# D574: A remote window says so in a band and dims itself when the engine is lost

2026-12-01. The PI: a remote window looks so much like a local one that it is hard to know it is
remote, and when the connection is lost it just freezes; it should have a Disconnect, "maybe next to
the stop", and the top bar is busy.

**Found.** With the engine killed the window did not hang (frames kept being drawn, the client
reconnected by itself and recovered when an engine came back), but it showed the last state as live:
*Tracking*, Stop and Record enabled, Rate and Latency as if current; the only sign was red text in the
status bar. That is the freeze the PI saw.

**Decided.**
- A band across the very top, teal, *Remote: this window controls the engine on host:port*, with
  **Disconnect**; the window title carries the address. It adds a row (28 px) to the window rather
  than a chip to the top bar, which has no room: at the default width a chip pushed the buttons into
  Rate and Latency. It replaces the status bar's *Engine: host* item.
- Disconnect is in the band, not beside Stop: one slip must not let go of an engine when the user
  meant to stop tracking. It closes the window; the engine and its run go on. A start screen to
  choose another engine is not built (asked of the PI).
- Engine lost: the band turns red, the pill reads *Offline*, Rate and Latency show –, the top bar is
  disabled, the keys do nothing, and the body is dimmed under a cover saying it is the last state
  received. The client's retry every second is unchanged; the window recovers by itself.
- One predicate, `engine_lost()`, drives all of it; `can()` is false when it holds.

Rejected: a chip or an extra button in the top bar (crowds it); disabling by hand each control.
Changes UI-SPEC 3 and 7, ENGINE-SPEC 6.3.
