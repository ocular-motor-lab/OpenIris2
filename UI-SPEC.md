# OpenIris 2: user interface specification

**Status:** draft, decisions from 2026-11-08. Items marked **[open]** still need a decision.

This document details the user interface of OpenIris 2. It extends section
[18 of the main specification](SPEC.md#18-user-interface), which gives the technology (Dear ImGui
and ImPlot, in the same process as the core) and the rule that every action goes through the
command registry. Here: how the interface is organized around a session, what each screen shows,
and the few changes the core needs to support it.

## Contents

1. [Goals](#1-goals)
2. [A session, as the interface sees it](#2-a-session-as-the-interface-sees-it)
3. [Screens](#3-screens)
4. [Setup](#4-setup)
5. [Adjust](#5-adjust)
6. [Monitor](#6-monitor)
7. [Always visible](#7-always-visible)
8. [Changes to the core](#8-changes-to-the-core)
9. [Look and interaction](#9-look-and-interaction)
10. [Decisions](#10-decisions)
11. [Open questions](#11-open-questions)

---

## 1. Goals

- **Show what matters now, hide the rest.** What you need while preparing (profiles, sources) is
  in the way while tracking. What you need while fitting a new subject (a few thresholds per eye)
  is a distraction during the experiment.
- **Per eye, clearly.** The two eyes often need different values. Each eye's controls sit next to
  its own image, and every control shows its effect on that image.
- **Safe during experiments.** While data is being collected, nothing important is one stray
  click away, and anything that does change is logged.
- **Nothing only the interface can do.** Every action is a command, so the same session can be
  run from MATLAB or Python ([SPEC 14](SPEC.md#14-commands-and-remote-control)).

## 2. A session, as the interface sees it

A typical session has three moments, with different needs:

| Moment | How often | What you do | What you need to see |
|---|---|---|---|
| **Prepare** | Once per experiment or rig | Pick the profile and source, name the session | Profiles, sources, all settings |
| **Fit the subject** | Every subject, and again if they move | Adjust a few parameters per eye until tracking is solid | Large camera images, per-eye controls and their effect, tracking quality |
| **Run** | Most of the session, usually recording | Watch that data is good, mark events | Traces, detected events, data quality; cameras only at a glance |

## 3. Screens

```
             ┌─────────┐   Start    ┌──────────────────────────────┐
             │  Setup  │ ─────────► │  Tracking                    │
             │ (idle)  │ ◄───────── │   [ Adjust ]  [ Monitor ]    │
             └─────────┘    Stop    └──────────────────────────────┘
```

- **Setup** exists only while idle. When tracking starts it is **gone completely**: no profile
  picker, no source list. Stopping returns to it.
- **Tracking** has two tabs, **Adjust** and **Monitor**, and you switch between them freely at any
  time, recording or not. Re-adjusting in the middle of a session (the subject moved, the lighting
  changed) is common enough that it must not mean going back through a guided flow.
- Starting tracking opens **Adjust**. Starting or stopping a recording **does not switch tabs**.
  **[open]** whether to remember the last tab between runs.
- The Setup screen and the two tabs share the [always-visible](#7-always-visible) top bar and
  status bar.

## 4. Setup

Shown only while idle.

- **Profile:** the list of built-in and user profiles, the description of the selected one, and
  *Save current setup as…*.
- **Source:** synthetic eyes, sample videos, video files, a recording, a camera. Each with a
  one-line description, a mark on the one in use, and the fields it needs (files, folder, camera).
  Videos and folders can be dropped on the window.
- **Processing:** *Process* a video or recording from start to end, as fast as possible
  ([SPEC 16](SPEC.md#16-offline-processing)).
- **All settings:** the full, searchable list (also reachable from Adjust, see
  [5.4](#54-advanced-settings)), including the settings that can change only while idle.
- A big **Start** button. Start is also in the top bar.

## 5. Adjust

For fitting the subject. The cameras are large; each eye's controls are next to its image.

### 5.1 Layout

```
┌──────────────────────────────┬──────────────────────────────┐
│  Right eye camera            │  Left eye camera             │
│  (large, with overlays and   │                              │
│   the region drawn on it)    │                              │
├──────────────────────────────┼──────────────────────────────┤
│  Right eye                   │  Left eye                    │
│  Pupil threshold   [====|  ] │  Pupil threshold   [===|   ] │
│  Pupil size        [ |====|] │  Pupil size        [ |===| ] │
│  Glint threshold   [=====| ] │  Glint threshold   [=====| ] │
│  Quality: 99.8% tracked      │  Quality: 97.1% tracked      │
│  [Copy to left eye]          │  [Copy to right eye]         │
├──────────────────────────────┴──────────────────────────────┤
│  ▸ Advanced settings                                         │
└──────────────────────────────────────────────────────────────┘
```

- **Eye order on screen [open]:** as the subject faces the cameras (right eye on the left of the
  screen, like the images) or by name (left eye on the left). The images and the control columns
  always use the same order.
- With one camera seeing both eyes (`eyes.layout` = split), the image is shown once with both
  regions drawn, and the two control columns sit below it.
- Each eye keeps its color everywhere: **left eye blue, right eye orange** (cameras, traces,
  quality, controls).

### 5.2 Subject parameters

Only the parameters that change from subject to subject. Which ones they are is declared by the
pipeline stages ([8.2](#82-subject-parameters)), and a profile can add or hide some
([8.3](#83-profiles-choose-the-adjust-set)). For the current pupil and glint stages:

| Parameter | Setting | Why it changes per subject |
|---|---|---|
| Pupil threshold | `pipeline.pupil.threshold` | Iris color, illumination, eyelashes, mascara |
| Pupil size range | `pipeline.pupil.min_area`, `pipeline.pupil.max_radius` | Pupil size and camera distance |
| Glint threshold | `pipeline.glints.threshold` | Corneal reflections vary with tears, glasses, contact lenses |
| Eye region | `eyes.<eye>.x`, `y`, `width`, `height` | Where the eye sits in the image |

Future stages bring their own: iris radius and torsion reference for torsion, Purkinje image
thresholds for DPI, reference frame and registration quality for retinal imaging
([SPEC 22.4](SPEC.md#224-retinal-images)).

- **Independent per eye, always.** Each eye has its own controls and values. A *Copy to the other
  eye* button copies all of this eye's subject parameters when they should match.
- **Each control shows its effect while you use it:**
  - thresholds tint the pixels they select (pupil: darker than the threshold; glints: brighter);
  - size limits draw the smallest and largest accepted pupil as circles;
  - the eye region is a rectangle you drag and resize on the image.
- **Reset** each parameter to the profile's value (right-click), with a mark on values that differ
  from it.
- **Quality per eye** under the controls: the share of samples tracked over the last few seconds,
  the pupil size, the number of glints found, so you see at once whether a change helped.

### 5.3 Changes while recording

Subject parameters **can be changed at any time, also while recording.** Every change is already
logged in the recording with a timestamp ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)),
so analysis can find and exclude the samples recorded while a value was changing. While recording,
the Adjust tab shows a red **Recording** banner as a reminder.

### 5.4 Advanced settings

At the bottom of Adjust, a collapsed **Advanced settings** section holds the full, searchable list
of settings (algorithm internals, analysis plugins, engine, recording, remote control), grouped by
section, as built today. Settings that can change only while idle appear there disabled, with the
reason. The same list is in Setup.

## 6. Monitor

For running the experiment. The traces are large; the cameras are small.

```
┌────────────────────────────────────────────────┬─────────────┐
│  Horizontal (deg)  ── right ── left            │  Quality    │
│  ░░ saccade      ▌blink      ▲ "stim on"       │  Right 99%  │
├────────────────────────────────────────────────┤  Left  97%  │
│  Vertical (deg)                                │  glints ok  │
├────────────────────────────────────────────────┤             │
│  Torsion (deg)                                 │             │
├────────────────────────────────────────────────┤─────────────┤
│  Pupil size                     [+ Add panel]  │ [cam] [cam] │
└────────────────────────────────────────────────┴─────────────┘
```

### 6.1 Trace panels

- **One measure per panel, each on its own axis.** Horizontal and vertical position are separate
  panels, never two lines sharing one axis, so each gets a sensible scale. Both eyes share a panel
  (left blue, right orange), each can be hidden.
- **You choose the panels:** add, remove and reorder them (*+ Add panel*, drag to reorder). The
  layout is saved in the profile, so a torsion profile opens with a torsion panel.
- **The panels available come from the measures being produced** ([SPEC 10](SPEC.md#10-measures)):
  only what the current pipeline and source provide is offered. Over the versions:

  | Panel | Measure | From |
  |---|---|---|
  | Horizontal position | pupil x, or gaze azimuth once calibrated | pupil stage |
  | Vertical position | pupil y, or gaze elevation | pupil stage |
  | Pupil size | pupil diameter (or area) | pupil stage |
  | Velocity | eye speed, with the saccade threshold drawn | saccade plugin |
  | Torsion | ocular torsion | torsion stage |
  | Head | head orientation (yaw, pitch, roll) and motion | IMU or head tracker |
  | Glints | number found, positions | glint stage |
  | Vergence | difference between the eyes | calibration |
  | Retinal motion | retinal displacement, registration quality | retinal stages ([SPEC 22.4](SPEC.md#224-retinal-images)) |
  | Any measure | any column of the samples, by name | any stage or plugin |

- **Plugins can add their own panels** ([SPEC 18](SPEC.md#18-user-interface)), for things a line
  plot doesn't show well (a gaze map, a torsion polar plot).
- One **time window** for all panels (2, 5, 10, 30 s), with all panels sharing the time axis.
  Each panel scales its own y axis automatically, or to fixed limits set per panel.
- In image pixels until calibration exists, then calibrated degrees.

### 6.2 Events, quality, cameras

- **Detected events on every panel:** saccades and blinks from the analysis plugins
  ([SPEC 12.5](SPEC.md#125-analysis-plugins)) as shaded spans; event markers (from the keyboard,
  the interface or remote commands) as ticks with their text.
- **Data quality panel,** per eye: the share of samples tracked in the last 10 s, pupil lost,
  glints missing. It turns amber, then red, when tracking degrades. **[open]** the thresholds:
  start with amber below 95% and red below 80% tracked.
- **Camera thumbnails** with their overlays, to glance at. Clicking one opens Adjust.
- **Mark an event** with one key (and a short text field for a message).
- No settings in Monitor.

## 7. Always visible

- **Top bar:** the state (Idle, Tracking, Recording, Error); **Start/Stop**; **Record/Stop
  recording** with the elapsed time; the session name; the live rate and latency. While tracking,
  the profile and source are shown as plain text (not controls).
- **Status bar:** latency (99.9th percentile), dropped frames, processing time, remote clients,
  each with a colored dot; *Details* opens the engine statistics and the event log.
- **Notices** appear briefly in a corner; errors stay longer. No dialogs block the screen while
  tracking.

## 8. Changes to the core

The interface needs four things the core doesn't have yet. All of them are useful remotely too.

### 8.1 Per-eye settings

Today a setting such as `pipeline.pupil.threshold` has one value for both eyes. Subject parameters
need one value per eye.

- A setting is declared **per eye** once. It then holds two values, addressed as
  `pipeline.pupil.threshold.left` and `pipeline.pupil.threshold.right` in the interface, profiles,
  the remote API and the logs.
- Setting the bare path (`pipeline.pupil.threshold`) sets both eyes: older profiles and simple
  scripts keep working.
- A stage reads the value for the eye it is processing, from the same per-frame snapshot as
  everything else ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)).
- The eye region (`eyes.<eye>.x` …) is per eye already, but can change only while idle. It must
  become **dynamic** (change while tracking), so it can be dragged in Adjust.

### 8.2 Subject parameters

Each declared setting gets a **role**: *subject* (shown in Adjust) or *advanced* (only in the full
list). Pipeline stages and sources set it when they declare their settings, so a new stage brings
its own subject parameters without any change to the interface. A subject parameter can also name
a **preview** the interface draws while it changes: *threshold-below*, *threshold-above*,
*size-range*, *region*.

### 8.3 Profiles choose the Adjust set

A profile can change the declared set:

```json
"adjust": { "add": ["pipeline.pupil.softness"], "hide": ["pipeline.glints.threshold"] }
```

For example, a profile without glints hides the glint threshold, and a retinal profile shows its
registration parameters instead of the pupil ones.

### 8.4 Quality per eye

The engine keeps, per eye, the share of samples tracked over the last 10 s (and pupil lost, glints
missing). The Adjust and Monitor tabs read it, the `status` command returns it, and remote clients
can watch it during an experiment.

## 9. Look and interaction

What the current interface already does, kept as rules:

- Dark theme with one accent color (blue) for anything interactive; red only for recording and
  errors; amber for warnings. Colors are never the only signal: each colored dot has text.
- Embedded fonts, sharp on high-DPI screens; numbers in a monospace font.
- **Keyboard:** Enter starts and stops tracking, R starts and stops recording, Space pauses
  videos, the arrow keys step one frame. **[open]** the key for marking an event (M?), and keys to
  switch between Adjust and Monitor (Tab? 1 and 2?).
- Videos and recording folders can be dropped on the window.
- Slow work (loading videos) runs in the background, with a message; the window never freezes.
- Every control has a tooltip: what it does, its units, its default, and its setting path.

## 10. Decisions

| Date | Decision |
|---|---|
| 2026-11-08 | The interface follows the session: **Setup** only while idle, then **Adjust** and **Monitor** as two tabs while tracking. Profile and source controls are gone while tracking. |
| 2026-11-08 | Tabs switch freely at any time; recording doesn't switch them. |
| 2026-11-08 | Subject parameters are **independent per eye**, with a *copy to the other eye* button. |
| 2026-11-08 | Pipeline stages declare which parameters are subject parameters; profiles can add or hide some. |
| 2026-11-08 | Subject parameters can be changed while recording; changes are logged; a banner reminds you that you're recording. |
| 2026-11-08 | The full settings list lives in a collapsed *Advanced settings* section of Adjust (and in Setup). |
| 2026-11-08 | Monitor shows trace panels, detected events on them, a data quality panel per eye, and camera thumbnails. |
| 2026-11-08 | One measure per trace panel, each on its own axis (horizontal and vertical separate). Panels are chosen from the measures available (torsion, head, velocity…), plugins can add panels, and the layout is saved in the profile. |

## 11. Open questions

1. **Eye order on screen:** as seen by the cameras (right eye on the left) or by name. See
   [5.1](#51-layout).
2. **Remember the last tab** between runs, or always open Adjust. See [3](#3-screens).
3. **Quality thresholds** for amber and red. See [6](#6-monitor).
4. **Keys** for marking events and switching tabs. See [9](#9-look-and-interaction).
5. **Exactly which pupil parameters** are subject parameters: is softness one?
6. **Default panels** for each built-in profile.
7. **Calibration** gets its own place in the flow (between Adjust and Monitor, or a third tab) once
   calibration is designed ([SPEC 23](SPEC.md#23-open-questions)).
