# SDK manual

For someone who writes a plugin for OpenIris 2: a camera or another source, a tracking step, a calibration, an
analysis. Plugins are written in C++ against a plugin kit that the program's build produces. The author's guide, page
by page, comes with the first release; this page is what to know before you start.

> **What is promised.** The C++ interface of a plugin is **not** promised (see below). What a plugin declares as data
> follows [what is promised](../../interfaces.md).

## What a plugin is

A module the program loads when it starts. It gives *components*: **sources** (cameras, video files, a headset),
**steps** that track the eyes, **calibrations** and **analyses**. It also gives what those need to be used: the
outputs a step produces, the settings it has, and ready-made profiles. Each computer turns plugins on and off
([the data pipeline](../user/data-pipeline.md#plugins)), and a lab's own plugin, built outside OpenIris 2 with the
plugin kit, is added the same way as the ones that come with the program (Teledyne cameras, webcams, the saccade and
blink analysis, DPI, Varjo headsets, and others).

A plugin is C++. A model trained in Python, or anything else, is exported to ONNX and run by a C++ step: there
are no Python plugins.

## The version policy

- **The C++ interface is not promised.** A plugin is rebuilt for each version of OpenIris 2: the interface favors speed
  over stability, so it changes when a faster way is found.
- **What a plugin declares as data is.** Its outputs, settings, components and profiles follow the marks of
  [what is promised](../../interfaces.md): a new one starts as *changing*, and what is marked *stable* only grows.

## The license

The program is licensed under the GNU AGPL, version 3 or later, with no exception for plugins: a plugin that links the
core is covered by it. The [clients](../user/clients.md) are under the MIT license, and this documentation under CC BY 4.0.

## What is here now, and what is coming

Here now: [what is promised](../../interfaces.md); the [commands](../reference/commands.md) and
[settings](../reference/settings.md) that are stable; [the data pipeline](../user/data-pipeline.md), which shows
how a profile uses steps, from the user's side.

Coming with the first release: getting the kit, a first plugin read line by line, and a page for writing a step,
a source, a calibration and an analysis; outputs and profiles as data; and testing, packaging and installing a
plugin, on Windows too.
