# User manual

OpenIris 2 is used by three kinds of people, and the manual has a part for each. Start with **Get started** if you have not
run the program yet.

| Part | For | Pages |
|---|---|---|
| **[Get started](get-started.md)** | Anyone | Install on macOS or Windows, then a first run with no camera: track synthetic eyes, record, open the recording |
| **Recording guide** | The person who runs sessions: the profile is set up, a participant sits down | [Record a session](record-a-session.md): from the start screen to a saved recording. [Calibrate](calibrate.md). [When something goes wrong](when-something-is-wrong.md) |
| **Profile guide** | The person who sets up a rig or an experiment: which cameras, where, which eye, which steps | [Set up a profile](profiles.md). [The rig and the eye model](rig-and-eye-model.md). [The data pipeline](data-pipeline.md), with the plugins and the system settings |
| **Scripts and data** | The person who controls the tracker from a program, or reads what it recorded | [Read the data](recording-folder.md): the files of a recording. [Script the engine](script-the-engine.md): every command. [The clients](clients.md): Python, MATLAB, C, UDP and Lab Streaming Layer |

The [reference](../reference/commands.md) lists the stable commands and settings, made from the program itself, and
[what is promised](../../interfaces.md) says what will not change. A plugin author has [the SDK manual](../sdk/README.md).

> **What is promised.** The app's screens, which the first two guides describe, are **not promised**: a later
> version may move a button or rename a tab. The files a recording writes and the commands scripts use are promised, and
> the pages that describe them say which parts.
