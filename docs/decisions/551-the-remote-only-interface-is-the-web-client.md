# D551. A computer that only connects to an engine uses the web client; the app stays one program

- **Date:** 2026-11-29
- **Who:** the PI (#45: "done with the webclient, no?")
- **Spec:** [ENGINE-SPEC 6.4](../spec/ENGINE-SPEC.md#64-where-the-code-lives), [ENGINE-SPEC 13](../spec/ENGINE-SPEC.md#13-open-questions) (question 2, settled)
- **Follows:** [D446](446-the-client-is-a-library-of-its-own.md), [D439](439-interface-choices-stay-in-profiles.md)

**The question.** The app contains the whole tracker, with OpenCV (image processing) and FFmpeg (video), also on a computer that only connects to an engine elsewhere: a bigger program to install, and those libraries must build there. Question 2 of ENGINE-SPEC 13 asked for a lighter app for that case, which would have needed what the interface shares with the engine (frames, samples, settings, events) in a small library of its own (#45, kept open since 2026-11-09 because the design did not depend on it).

**The decision.** The remote-only interface is the web client (`clients/web`, #67): a computer that only connects opens a page in a browser and needs no tracker, OpenCV or FFmpeg. It has the app's Setup, Cameras, Eyes, Calibrate, Monitor and Record, and its README says what it lacks (playing files, which is local only; what needs a pixel's size in mm or the rig's geometry, which the engine does not send; placing the eye model by hand and the other calibrate tools that need them). The app stays one program that can run its own engine or connect to another. No lighter native app is planned.

**What stays true.** The web client still reaches the engine through `clients/web/bridge.py` (Python), which carries JSON-RPC over WebSocket until the engine speaks WebSocket itself (ENGINE-SPEC 9, step 11, not built); the bridge listens on `127.0.0.1`. A remote-only native app can come back as its own issue if a computer cannot run a browser and the bridge; the split it needed (D446's library) is where it would start.

**Not taken.** Moving the shared parts of the interface into a library of their own now, to build an app without OpenCV and FFmpeg: it duplicates what the web client gives for the remote case, and the pages the web client lacks need the engine to send more (the rig's geometry), not a smaller app.
