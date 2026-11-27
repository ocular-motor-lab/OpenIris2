# OpenIris 2: user interface specification

**Status:** decisions from 2026-11-08 on, implemented on `main`, Calibrate included
([12](#12-calibrate)). Items marked **[open]** still need a decision. Reviewed against the code on
2026-11-15: where the app differs, the section says so (*as built*, *not built*); what's marked
*draft* (5.6) isn't built.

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
5. [Cameras and Eyes](#5-cameras-and-eyes)
6. [Monitor](#6-monitor)
7. [Always visible](#7-always-visible)
8. [Changes to the core](#8-changes-to-the-core)
9. [Look and interaction](#9-look-and-interaction)
10. [Decisions](#10-decisions)
11. [Open questions](#11-open-questions)
12. [Calibrate](#12-calibrate)
13. [Settings for anyone](#13-settings-for-anyone)
14. [Debug](#14-debug)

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
             ┌─────────┐   Start    ┌───────────────────────────────────────────────┐
             │  Setup  │ ─────────► │  Tracking                                     │
             │ (idle)  │ ◄───────── │  [ Cameras | Eyes | Calibrate | Monitor ]     │
             └─────────┘    Stop    └───────────────────────────────────────────────┘
```

- **Setup** exists only while idle. When tracking starts it is **gone completely**: no profile
  picker, no source list. Stopping returns to it.
- **Tracking** has four tabs, in the order a session goes (the PI, 2026-11-15: "have the cameras
  first. Then the tracking adjustments. Then calibrate, then monitor"): **Cameras** (the rig: what
  each camera sees, its image and settings), **Eyes** (the tracking on each eye: its subject
  parameters, [5](#5-cameras-and-eyes)), **Calibrate** ([12](#12-calibrate)) and **Monitor**
  ([6](#6-monitor)). You switch between them freely at any time, recording or not. Re-adjusting in
  the middle of a session (the subject moved, the lighting changed) is common enough that it must
  not mean going back through a guided flow. (Before 2026-11-15: *Adjust*, with Eyes and Cameras
  as two views inside it, then Monitor and Calibrate.)
- In **debug mode** (a system setting) a fifth tab, **Debug**, comes after Monitor
  ([14](#14-debug)).
- Starting tracking opens the first tab, **Cameras**. Starting or stopping a recording **does not
  switch tabs**.
- Tabs and views switch by clicking; there are no keyboard shortcuts for them.
- The Setup screen and the tabs share the [always-visible](#7-always-visible) top bar and status
  bar.

## 4. Setup

Shown only while idle. **Only the profile**: the start screen has the profiles with **New** and
**Edit** beside them, the selected profile's description, the source it uses, a big **Start**, and
**Play** and **Process** side by side under it (a recording or videos in place of the cameras,
[SPEC 16](SPEC.md#16-offline-processing)). Settings is in the menu; Edit opens it on the profile
(the PI, 2026-11-16: New and Edit "next to the drop down… instead of the settings at the
bottom").

**A profile with a step whose component isn't here** ([PLUGINS-SPEC 21.4](PLUGINS-SPEC.md#214-where-an-off-plugin-goes))
loads all the same, so it can be changed: a red line under the source says it can't start and
why ("eye_model.manual isn't available"), Start is off (its tooltip says the same), loading says
so, and Edit opens the Data pipeline on that step. There it's a box with a red border, *Not
available*, in its list's place; its card says why, offers **Replace with** (any component of its
list) and **Remove this step**, and that its settings are kept and saved with the profile.

**The profiles: one list** (the PI, 2026-11-15: "suggest the frequently used ones and hide all
the others under, maybe grouped by plugin"; then, the same day, "I don't like the mix of radial
button select and drop down": radio rows above a dropdown were tried, and gone). One dropdown, the
width of the card:

- **Closed,** it shows the profile in use ("Default setup (synthetic eyes)" with none): the last
  one used, loaded again at start ("loading…" while it loads).
- **Open:** a search field, then the ones used most, one click each: the loaded profile first
  ("loaded"), then the ones started most on this computer, four rows at most, each with its count
  ("12 starts"). A start counts when tracking starts with it; loading one to look at it doesn't.
  The counts are in the app's preferences (`profile_starts`), beside the last profile. Then, in
  bold so it's seen that it opens, **All
  profiles (N)**, which opens in place, the list staying open: every profile, grouped by who brings
  them: *This recording*, *Yours*, *OpenIris 2* (the core's: the basic synthetic eyes, the demo
  video, the latency test), then each plugin's under its title (*DPI*, *Realistic synthetic
  eyes*, *Teledyne cameras*, *Webcam*…), from `profile.list`'s `plugin`
  ([PLUGINS-SPEC 22.4](PLUGINS-SPEC.md#224-profiles-from-plugins)). With nothing started yet, the
  list is all of them at once. Typing in the search field shows every match, grouped. A profile of
  yours the app can no longer read (a format that's gone) isn't listed. Settings · Profile in
  Settings groups them the same way.
- **New** beside it: a name and a camera type, then a profile of yours made from scratch: that camera type with the rig it gives when
  it is chosen ([PLUGINS-SPEC 8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)), no steps, every other setting
  its default, nothing of the profile in use; and Settings opens on its Data pipeline to add the steps. **Copy**: a name, then a copy of the
  profile in use under it, yours, and Settings opens on its Data pipeline to change its source and steps. A name already used is
  refused. **Edit**
  opens Settings on the profile in use, on its Data pipeline, built in or yours (the PI,
  2026-11-16): a built-in one stays read-only ("changing them should require saving a new one"), so
  what changes is asked about when Settings closes: saved as a new profile, named after it
  ("…, mine") to start with. Settings changed while a built-in profile is loaded (the subject parameters
  while tracking) stay unsaved changes, and quitting offers to save them as a new profile.

**When profiles are saved** (the PI, 2026-11-16): only when asked. New writes the copy at once; Save and Save as in Settings · Profile; and two questions. **Quitting** with
unsaved changes asks Save (Save as new profile for a built-in one), Quit without saving, or
Cancel. **Closing Settings** with changes made while it was open asks the same: Save, **Keep
unsaved** (Settings closes, the changes stay in use and quitting asks again) or Cancel (back to
Settings); changes from before it opened (the subject parameters in Eyes) don't ask by themselves.
Saved on their own, outside profiles: each camera's rig (`rigs.json`), the plugins that are on, this
computer's folders, the last profile and the start counts.

While a file plays
in place of the cameras ([SPEC 16](SPEC.md#16-offline-processing)), the source line says what
("The recording demo in place of the cameras", and whether this profile's steps or its own process
it), with **Reprocess** and **Back to the cameras**. While a recording is open the profile list
starts with *This recording*: **As recorded**, its own steps and settings (2026-11-09).

**Hardware is taken only at Start.** Choosing a profile or a source never opens a camera: a
camera source opens its device when tracking starts and gives it back when it stops
(`FrameSource::open()` / `close()`). Starting runs in the background; until the first frames
arrive the window shows a spinner and "Starting the camera…" (for a webcam; "Loading the sample
videos…" for the demo video, "Starting…" for the others) (opening a camera can take seconds,
and macOS asks for access the first time). If the camera can't be opened, a notice says why and
the app goes back to idle.

The app remembers the last profile loaded and loads it again when it starts (in its preferences,
`~/Library/Application Support/OpenIris2/preferences.json` on macOS, `%APPDATA%\OpenIris2` on
Windows, `~/.config/OpenIris2` on Linux). If it can't be loaded (deleted, a camera unplugged), a
notice says so and the default setup is used.

**Settings** is one window whose tabs follow the data from camera to file (also opened while
tracking). (*As built:* the tabs are Profile · Plugins · System, 13.1; it opens from the ☰ menu,
at Profile's Data pipeline, and from the start screen's **Edit** and **New**; there's no Tools
menu. The recording settings, in System and in the Recording box, end with **Open recordings
folder**, then the warning when a cloud service syncs it or it's on a USB drive.) It can be moved out of the main window. Each step's card holds its
component and its settings: its own, named after the step, and a shared one (the pupil threshold) in
the card of the last step that uses it. Steps change while idle or tracking (while tracking the live side is made again for them, SPEC 7.3), not while recording or calibrating. Only the settings of what's
in use appear: a component that no step uses (another source, a pupil finder not chosen), or one of
a plugin that's off, keeps its values but isn't shown. The tabs (2026-11-16,
[13.1](#131-the-tabs)): **Profile · Plugins · System**. *Profile* is the profile in use and three
views of it: **Settings**, every setting of what's in use, for anyone, with a search
([13.2](#132-the-settings-view)), then the graphical **Rig** and **Data pipeline**; Settings opens
on it. Settings that are one thing (a rectangle, a range) are one row
([13.3](#133-setting-controls)).

- **Profiles:** the built-in and user profiles, one line each: the name (*LOADED* by the one in
  use) and its description cut to fit, all of it on hover and, for the one selected, under the
  list; a **search** above (every word, in the name or the description) with how many match.
  Double-click loads. **Load**, **Save** (into the
  loaded profile), **Save as…**, **Rename…**, **Delete…** (commands `profile.load`, `profile.save`,
  `profile.rename`, `profile.delete`). Editing a profile is: load it, change things in the other
  tabs, Save. Built-in profiles are read-only: Save as… a new name. A built-in profile that needs a
  plugin that's off isn't listed; one of yours is marked with what it needs (*Needs DPI, which is
  off*, in amber), and loading it asks to turn that on first
  ([PLUGINS-SPEC 21.4](PLUGINS-SPEC.md#214-where-an-off-plugin-goes)).
- **Rig** (draft 2026-11-11, the PI; *superseded* by the built Rig tab, the next item; not built
  from this draft: the three views to snap to, a scene camera's and a chin rest's outlines, where
  each number came from, and **Calibrate the cameras…**), before Data pipeline: the hardware's geometry,
  drawn in 3D with its measurements, and edited there ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration)).
  - **The drawing:** the head with its two eyes, each camera (with the cone of what it sees, to its
    eye or the face), its lights, the screen (or a headset's displays), a scene camera; a chin rest,
    bite bar or headset outline. Each camera and display is **fixed to the world or to the head**
    (a desktop screen and eye tracker, or a VR headset, the two most distinct cases): the
    head-fixed parts are drawn with the head and move with it. Labeled measurements on it: the
    distance from each eye to its camera and the camera's direction seen from the eye, the distance
    between the eyes, the screen's size and distance, the lights' places. Drag to turn it; three
    views to snap to (from above, from the side, from the subject). Drawn as lines in the window
    (no 3D engine), only while the tab is open: no cost to tracking.
  - **The card** at the side, as in Data pipeline: clicking a camera shows its numbers (fixed to
    the world or the head, lens, mirror, place), the screen its size and distance (the same settings as Calibrate's *Targets are
    shown on*), the head the distance between the eyes and where the eyes usually are. Changes
    redraw at once. Each number says where it came from: typed in, or the camera calibration tool, with its date.
  - **Calibrate the cameras…** opens the camera calibration tool (PLUGINS-SPEC 8.9; later), here,
    not in Tools: it measures what this tab shows. (*As built,* the ☰ menu has a greyed *Camera
    calibration (later)*, as 7 says. **[open]** Where the tool opens: here, or the ☰ menu.)
- **Rig** ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration), built 2026-11-11):
  the rig drawn in 3D on the left (the head and the eyes, dashed, where eyes
  usually are, no subject's exactly, and this subject's, solid, where the 3D eye model found them,
  PLUGINS-SPEC 8.12; the rig's frame at the point between the eyes, an arrow for each axis toward
  its positive side, +x forward, +y left, +z up (the PI, 2026-11-19: "so we know what's what and what
  is positive"); each camera a small body at its pose with a pyramid for what it sees (its sensor and focal length)
  and a tab on its top for its image's up, and its line to the eye it sees, dashed through a mirror (the body too),
  where its image in the mirror is; each light a cone along its axis, its sides at its beam, and an arrow along the axis; the
  shapes and the signs of the angles are in the drawing's tooltip (PLUGINS-SPEC 8.14), and the text on it is only what is needed: L and R at the eyes, x, y and z
  on the axes, a camera's number, the screen's distance; the screen straight
  ahead with each eye's line of sight to its center; head-fixed parts in the accent color,
  world-fixed in amber), turned by dragging, zoomed by scrolling, moved by right-dragging,
  double-click to see it all; as tall as the column shows, the wheel over it zooming, never
  scrolling (the PI, 2026-11-19: "keep it larger, ok if we have to scroll to see the eye
  previews"). Under it, scrolled to, **what every camera would see**, all together (the PI,
  2026-11-14; it was in each camera's card): a typical subject's eyes looking at the screen's center,
  drawn with the rig as it is by a component that simulates eyes, each camera where its pose puts it and
  aimed where it points, the eye centered or not, again whenever the rig changes; as if
  facing the subject, the right eye's cameras on the left, each framed in its eye's color and
  labelled ("Camera 3 · right eye"); in one row when they fit, else a row per eye. Clicking one
  scrolls to its camera's card and marks it. On the right, first, a **Cameras** card ([PLUGINS-SPEC 8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)):
  the **Camera type** (the profile's type's title, read only: one type for all the cameras, chosen with the profile), how many
  cameras there are, **Add camera** (one more, the last, at the type's default placement) and **Remove camera** (the last; the others keep
  their numbers), both off while tracking and while a file plays (its cameras are the file's) and at the type's limits (the synthetic eyes
  two, a headset two, a webcam one), with the reason on hover. To start from another rig, copy its profile. Then a card per camera: the distance and the
  size of a pixel at each eye it sees, then its settings (what it's fixed to, the mirror, its rotation, its place,
  the lens; the lens's center and distortion folded); then the eyes and the lights (the
  distance between the eyes, the lights and what they're fixed to: the rig's, not a camera's); then
  the screen (the same numbers as Calibrate's *Targets are shown on*); then a **Head** card (2026-11-24, the PI: *"will the tolerances for head
  position be added to the rig settings?"*): how far a subject's head may be from where the rig puts it, six rows (forward, left, up in mm;
  yaw, pitch, roll in deg), the width of the eye model's prior on each (`rig.head_tolerance.*`, PLUGINS-SPEC 8.5.3), 0 holding that dimension.
  What's typed here is kept on
  this computer, for those cameras. **Each number's reset arrow goes back to the profile's number** (the declared default for one the
  profile gives none): the rig is the profile's, and nothing in it is the source's (PLUGINS-SPEC 8.15). The engine gives it as what
  reset goes back to (`settings.describe`'s `profile`, `profile.status`'s `values`), as for a profile's values. There is no button
  that forgets a whole camera's numbers, or the eyes' and lights', at once: a rig is started from a profile that has one (*Copy*), and
  `rig.reset` is a command that puts a camera's back as the profile has it.
- **Data pipeline:** everything from the sources to calibrated data and events, as one **data flow
  diagram** on the left and, at the side, the card of the box selected. Clicking a box selects it
  (outlined in the accent color) and shows its card in the side column; the diagram never moves.
  Nothing selected: a short hint. Under the diagram, one add button per kind ([13.4](#134-adding-to-the-data-pipeline)).
  - **The diagram:** each source and each **step** is a box (the source, whole-frame steps, eye
    steps, calibrations, analysis), in the order the engine runs them; a line runs from each output
    to the steps connected to it ([PLUGINS-SPEC 18.3](PLUGINS-SPEC.md#183-connections)), so two
    glint steps each feed only what reads them, and nobody draws a line by hand; an input nothing
    before it produces is amber, and so is its box; outputs nothing uses are dim. Hovering a box
    lights its lines. Everything drawn comes from declared contracts: the source's box shows what it
    produces from what each camera sees (`source.describe`: eye cameras give *Eye image*, a camera
    that sees the face gives *Whole frame (face)*, every source *Cameras*), never what the steps
    happen to read; names come from the output definitions. The only thing the core produces
    outside a box is the calibration targets.
  - **What can change while tracking:** settings apply live, except those read when tracking
    starts, greyed while tracking (hover says why). Remote control's are read when the app
    starts: tagged **after restart**. The source changes only while stopped; the steps also while tracking, not while recording or
    calibrating (SPEC 7.3).
  - **Sinks** ([PLUGINS-SPEC 3.8](PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients)):
    a recording's three files: *Samples file* (red: the measures kept, and the shapes), *Events
    file* (pink: what the pipeline found, the types the record list has, in `<session>_events.tsv`; the log is always kept, in `<session>_log.jsonl`) and *Camera videos* (teal:
    the frames, with their switch and compression); then *Monitor* (green) and *Remote clients*
    (violet),
    compact boxes in a last
    column, color coded, with **no lines** to them (one per output would be too many): each output
    has a dot of the color of each sink that takes it, and each sink's box says how many outputs
    and events it takes, in its own terms: the samples file its outputs and **columns**, the events
    file its event types, the videos their cameras. Clicking one shows the full list and its
    settings.
  - **What a recording keeps** (the profile's `record` list, PLUGINS-SPEC 3.8): the Samples file's card
    has a switch per output it can keep; the red dot on each output is the same switch (filled:
    kept; a ring: could be, isn't; click to change). Only kept outputs get columns in the samples
    file; the pupil outline is the shapes file. Frame timing, events, commands, settings changes
    and models are always kept. Changes apply from the next recording and are saved with the
    profile. Adding and removing sinks themselves comes later.
  - **The source's card** (2026-11-25, the PI: *"Change the source type in the data pipeline window does not make sense at
    all"*): which source it is, read only, with its line; no dropdown and no *Source* in the Add row. The source is the
    profile's, chosen with the profile (the start screen's list has one for each kind of source), and its cameras and
    lights are the Rig's (*Open the rig*). Then its device's settings (the webcam's camera, its size and frame rate), and
    each camera's: what it sees, the eye regions and the camera controls (easiest in the Cameras tab); in a card of its
    own, so the rows line up with the text above. A simulator's world (its subject, look and image) is in the Rig,
    folded (13.2). Files dropped on the window (videos, a recording) are still set up here, with **Cancel**; *As built,
    before 2026-11-25:* a dropdown of synthetic eyes, sample videos, a camera and files in place of the cameras. Open rows, as the Settings view's Rig group has them: no
    sections to open, and no search of their own (the PI, 2026-11-14; the Settings view has the search). Files ([SPEC 16](SPEC.md#16-offline-processing), 2026-11-09):
    - *Videos instead of the cameras:* one path per camera of the profile's source, in camera
      order, each labelled with what its camera sees ("Camera 0 · sees the left eye"); **Open**
      plays them in place of the cameras, **Reprocess** runs them from start to end into a new
      session. Both need one video for every camera.
    - *A recording:* its folder (the last recording filled in), *With its own steps and settings*
      (the profile *As recorded*; off, this profile's steps process it), **Open**, **Reprocess**.
    - While a file is open, the card starts with what plays, **Reprocess** (what's open) and
      **Back to the cameras**. The profile's source doesn't change: its box in the diagram is named
      after the file ("Recording demo", "Videos").
    - Dropped videos fill the paths in name order, one per camera; a dropped folder fills the
      recording's. A remote window greys both options: files play only on the engine's computer.
  - **A step's card** (2026-11-10): its name (the component's, followed by the step's ID when they
    differ, as for a second copy: *(glints.blob-2)*) and what it does; **Component**, a menu when another component of the same
    kind produces some of the same outputs: choosing one puts it in the step's place, and what read
    those outputs keeps reading them (`pipeline.replace`; component IDs only on hover); **Inputs**,
    each with the step it comes from, a menu when more than one step could feed it, and *None* for
    an optional one (`pipeline.connect`); **Read by**, the steps that read its outputs; then its
    settings. Per-eye subject parameters are only named there ("Per eye, in the Eyes tab"). A step
    whose input is missing says so. Below, **About this step**, collapsed at first: open, a box that
    scrolls past a height, with the component's kind (and *What's this?*, its page in Plugins help),
    what it reads and produces (an output opens its definition) and how it works (2026-11-09). Last,
    under a rule, **Remove**, a small button at the card's top right (`pipeline.remove`: what it fed
    connects to another step that produces it, if any). It used to sit between the inputs and the
    settings as plain text, where the PI missed it (2026-11-14).
  - **Three bands, in the order they run** (2026-11-10). *Every frame* on top: the source, the
    steps on the images, and each calibration's every-frame step after the eyes (the measures to
    calibrated data with the model in effect; a colored edge, in calibration's color). *Calibration*
    under it (the PI, 2026-11-19: *"the calibration row for things that happen during calibration,
    the fits. or maybe also the ones that are constant"*), in calibration's color (yellow-green):
    **two boxes per calibration** (the PI, 2026-11-11), its every-frame step in the row above and,
    in this one under it, dashed, what fits that model: **its procedures together in one box** (*Calibrate: 3D eye
    model*, "1 target · a grid of targets" under the title; one procedure: its own name, *Set head
    reference*), started and stopped in the Calibrate tab, with the models it makes among its
    outputs and their state ("fitted 10:42", amber "none yet"); and the models the core gives (the
    rig). *After each sample* at the bottom:
    analysis, on its own thread. Lines that carry the last value (models) are dashed: from a calibration to another step
    that reads its model (the eye model to torsion).
  - **What each box runs on**, under its title (2026-11-10, PLUGINS-SPEC 19.4): the source, its
    cameras and what they see ("6 cameras, 3 per eye", "1 camera: right eye", "1 camera: face");
    a calibration, which eyes it works for ("each eye", "right eye", "both eyes together", "…, from
    its first image" when an eye has several). An eye step says how many images it runs on each
    frame on its image input, where it belongs (the PI, 2026-11-19): *Eye image × 2*, "× 6, 3 per
    eye", "× 1, right only". A frame-set step runs once per frame and says nothing. Boxes and cards
    carry no step numbers (the PI, 2026-11-19: "don't know when I would use that").
  - **Models in their own color** (the PI, 2026-11-19): their ports, names and lines a gray leaning
    to calibration's violet; a model missing is amber.
  - **The rig is no box and has no lines** (2026-11-24, PLUGINS-SPEC 8.14; before it, the cameras'
    model came out of the source's box, 2026-11-19): steps read it from the settings. The source's card
    opens Settings · Rig (*Open the rig*), where it's typed in. It replaces the *Rig* box at the start of
    the calibration band (2026-11-11, itself in place of the *Target display* box): the screen the
    targets are on isn't in it (`rig.screen.*`, in Calibrate; the target display's, later).
    A model the band reads that no box makes (one loaded with a calibration record whose step isn't in
    the profile) still gets a box of its own, titled by its definition.
  - **Calibration and analysis components are steps like any other**: they get cards and are added
    like them.
  - **Add** (in the side column, 2026-11-14, [13.4](#134-adding-to-the-data-pipeline)): one kind
    at a time (*Sources*, *Tracking*, *Calibration*, *Analysis*, *Sinks*), opened by the add
    buttons under the diagram, with a search across the kinds and one line per component: its name,
    its short line, **Add**; what can't be added yet says what it needs first, and opened, which
    step to add. Adding puts the step where what it reads places it (`pipeline.add`) and never
    replaces one: P1 can be added next to the blob finder. Another component in a step's place is
    chosen in its "Component". (*Sources* and *Sinks* list no components yet: a second source and other
    sinks come later, 13.4.)
- **Plugins** ([PLUGINS-SPEC 21.5](PLUGINS-SPEC.md#215-the-plugins-tab)): every plugin found, under
  *Shipped with OpenIris 2* and *Added on this computer*, one line each: a switch, its title and
  its line (or, in amber, why it can't load), with a **search** above and how many are on. A row
  opens to show what it gives, what of it the profile uses, whether it's loaded, its version and
  where it came from. A change takes effect at once (`plugins.set`) and is kept for this computer.
  The switches grey while tracking, and for a plugin the profile uses (hover names its steps).
- **System:** what a recording saves and where (also reachable from the Recording and Camera videos
  boxes in the pipeline), then the engine, profiles folder, remote control and interface: each
  group always open, under a group header, not a section to open (the PI, 2026-11-14), with a
  search above; in two columns when the window is wide enough, as the Settings view
  ([13.2](#132-the-settings-view)).

## 5. Cameras and Eyes

For checking the rig and fitting the subject: the first two tabs.

- **Cameras** (the first): every camera's whole frame, for the rig: which camera shows which eye,
  camera settings, cameras that don't show an eye.
- **Eyes**: one panel per eye, for fine adjustment of the subject parameters.

### 5.1 Eyes view

```
┌──────────────────────────────┬──────────────────────────────┐
│  RIGHT EYE                   │  LEFT EYE                    │
│  (its region, with overlays) │                              │
│                              │                              │
├──────────────────────────────┼──────────────────────────────┤
│  Pupil threshold   [====|  ] │  Pupil threshold   [===|   ] │
│  Pupil smoothing   [|      ] │  Pupil smoothing   [|      ] │
│  Smallest pupil    [=|     ] │  Smallest pupil    [=|     ] │
│  Glint threshold   [=====| ] │  Glint threshold   [=====| ] │
│  [Copy to left eye]          │  [Copy to right eye]         │
└──────────────────────────────┴──────────────────────────────┘
   (Settings: the ☰ menu opens a separate window)
```

- **A webcam** (a camera that sees the face): each eye's panel shows the level, fixed-scale eye
  image the face stage resampled (it follows the head), with the iris and the eyelid outline its
  steps declare ([8.2](#82-subject-parameters)). The face stage's subject settings (blink ratio,
  minimum score, field of view) are not per eye: they're shown once, below both eyes. (*Since
  2026-11-14,* none of them declares a preview, so none is a subject parameter: they show with
  *Show all settings*, and in Settings · Tracking.) In the
  Cameras view a face camera shows each eye's square (since 2026-11-17 not the face step's marks:
  the Cameras view has none); its eyes are found on every frame, so it has no eye regions to drag.
- **One panel per eye some camera sees, as if looking at the subject:** the right eye on the left
  of the screen, the left eye on the right. This is the default; a setting can swap it. A camera
  on one eye only: one panel, the width of the window. No camera on either eye: both panels, each
  saying so.
- **Each panel shows the eye's region,** whatever camera it comes from: with one camera per eye,
  its frame (or the region set in it); with one camera seeing both eyes, the half that shows that
  eye. Fixed to the region: no zoom or pan.
- **An image of both eyes together** (a webcam network's strip, PLUGINS-SPEC 19.4): one panel,
  *Both eyes*, the whole width, above the eyes' own (alone when no image is one eye's), showing
  where its step cut it in that frame, at most 4 times its pixels.
- **Several cameras on an eye** ([PLUGINS-SPEC 19.4](PLUGINS-SPEC.md#194-cameras-and-views)):
  the panel shows each view's image side by side, labeled with its camera ("Left eye · camera 1"),
  each with what was measured on it, and under each image its own subject parameters, one slider
  per image on each row ([8.1](#81-per-eye-settings)); a parameter's preview shows on the image
  whose slider is in use. **Same for all its cameras** gives the eye's other cameras the first
  one's; **Copy to the other eye** copies camera by camera.
- **The eye's subject parameters sit under its image** ([5.3](#53-subject-parameters)).
- Each eye keeps its color everywhere: **left eye blue, right eye orange** (labels, traces,
  controls).

### 5.2 Cameras view

Every camera, whole sensor, up to three in a row (six cameras: two rows). The frame appears
where the camera's region of interest (ROI) is on the sensor; the rest of the sensor is dark.
Used for:

- **What each camera sees:** under each camera, a **Sees** dropdown: left eye, right eye, both
  eyes, face, scene, retina, nothing, or a view a component adds (setting `rig.camera<N>.sees`, the profile's: the left eye for camera 0, the right for camera 1, nothing for the others, until the
  profile says otherwise).
  Which camera tracks which eye follows from it. Each eye's region is a rectangle drawn on its
  camera that you drag and resize; with no region set it's what the source says, all the camera
  sends when it sees one eye, or half of what it sends when it sees both. The region setting is the
  eye's first view's: an eye's other cameras are outlined in its color, the whole image they send.
- **The hardware ROI and the eye regions are different things,** the same with one camera per eye
  or one for both. The ROI is the camera's: what the sensor sends, set once for consistent videos
  and frame rate (or following the eye, [5.6](#56-the-roi-following-the-eye-draft)). An eye region is where the eye steps look within it: to separate the eyes in a
  shared camera, or to leave out a shadow or an eyelash. Regions are drawn on the sensor, so they
  stay where they were drawn when the ROI moves; the core cuts them to what the camera sends, and
  ignores one wholly outside it (the automatic region is used instead).
- **Camera settings:** the hardware ROI, exposure and gain, under each camera, with the frame size
  and the rate the camera reaches. The ROI is **not dragged**: what lies outside it can't be seen,
  so dragging it would be blind. Instead:
  - **arrow buttons** move it by a chosen step (2, 8 or 32 px), watching the live image;
  - **Center eye** moves it so the eye is in its middle (command `camera.center_roi`). How the eye
    is found is up to the camera source: one that can takes a single full-sensor frame
    (`FrameSource::grab_full_frame`) and the core finds the eye in it with the pupil's quick
    first pass and that eye's subject parameters; otherwise the last tracked pupil is used;
  - **width and height** sliders resize it around its center; **Full sensor** restores it.
  Smaller frames let the camera go faster. The synthetic cameras simulate all three (brightness scales
  with exposure × gain and saturates; gain amplifies noise; the frame period is never shorter
  than the longest exposure), so this works before real cameras exist. Every camera source names
  these settings the same way: `source.<name>.camera<N>.roi.x|y|width|height`, `.exposure` (ms),
  `.gain` (dB).
  **A setting is what was requested; what the camera applied is beside it** (PLUGINS-SPEC
  [8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), step 0). The camera's report
  (`source.describe`'s `report`, `FrameSource::report`) gives the exposure and gain it applied, and when
  one isn't what was asked (the camera cut it to its range or its steps, or the frame rate cut the
  exposure) the row has a dim line under it, *applied 1.9 ms*, with the reason on hover; the frame
  size above is the ROI as the camera sent it, and a note under the controls says where the camera
  cut the window or the frame rate. Nothing is shown where they agree, or where the camera can't say
  (a webcam, a file: no report, nothing invented). The camera's name and serial number are on
  hover over *Camera N*. The frames carry the same (`exposure_ms`, `gain_db` in the frames file,
  [file-formats.md](../file-formats.md#frame-timing-_framestsv)); an automatic exposure, which a
  camera that has one reports, is therefore recorded as it varied.
- **What the steps found, on each camera:** the marks the steps declare
  ([8.2](#82-subject-parameters)), drawn on the whole sensor: the frame's (a face, on the camera
  it names), and each view's on its camera (the pupil, the glints, the iris), with the square a
  step cut a view from (a webcam's eyes) in the eye's color. What isn't found ("No face") is said
  in the camera's corner; an eye's ("Pupil not found") only on its own image in the Eyes view.
- **Cameras that don't show an eye:** scene cameras, retina cameras, face cameras
  ([SPEC 22](SPEC.md#22-doors-kept-open)), shown with their own overlays, if any.
- **Checking the rig:** illumination, head position, framing, all at once.

### 5.3 Subject parameters

Only the parameters that change from subject to subject. Which ones they are is declared by the
steps ([8.2](#82-subject-parameters)): the settings of the steps in use that declare a preview,
something to draw on the eye while they change; nothing else.
Profiles don't choose them (2026-11-14, [8.3](#83-profiles-choose-the-monitor-panels)). For the
current pupil and glint stages:

| Parameter | Setting | Why it changes per subject |
|---|---|---|
| Pupil threshold | `pipeline.pupil.threshold` | Iris color, illumination, eyelashes, mascara |
| Pupil smoothing | `pipeline.pupil.blur` | How grainy the eye's image is: the light on it, the camera's gain, how dark the pupil is against the iris |
| Smallest pupil | `pipeline.pupil.min_radius` (the largest is the iris: the iris width over the pixel size, PLUGINS-SPEC 8.13) | Pupil size and camera distance |
| Glint threshold | `pipeline.glints.threshold` | Corneal reflections vary with tears, glasses, contact lenses |

How wide the iris looks is the subject's too, but it's found at calibration or set in Calibrate by
hand, not here; its typical width is a constant, not a setting ([12](#12-calibrate); [PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)).

Each step declares its labels too ("Pupil threshold"); the interface doesn't make them from the
paths.

**Show all settings** (2026-11-14, the PI; a small switch at the bottom of the tab since
2026-11-15, "does not need to be so prominent"): under the eyes,
every other setting of the tracking steps in use (the whole frame's and the eyes'), step by step as
the Settings view has them ([13.2](#132-the-settings-view)), in two columns when the window is wide enough.
Which settings change from subject to subject isn't always known in advance: this way any of them
can be tried while watching the eyes. Off when the app starts.

The eye region is set in the Cameras view. Future stages bring their own subject parameters: iris
radius and torsion reference for torsion, Purkinje image thresholds for DPI, reference frame and
registration settings for retinal imaging ([SPEC 22.4](SPEC.md#224-retinal-images)).

- **Independent per eye, always.** Each eye has its own controls and values. A *Copy to the other
  eye* button copies all of this eye's subject parameters when they should match.
- **Each control shows its effect while you use it:**
  - thresholds tint the pixels they select (pupil: darker than the threshold; glints: brighter);
  - smoothing shows what the pupil threshold selects on the image smoothed that much;
  - size limits draw the smallest and largest accepted pupil as circles.
- **Reset** each parameter to the profile's value with the small circular arrow at the end of its
  row (shown only when it differs), or right-click; a dot marks values that differ.

### 5.4 Changes while recording

Subject parameters **can be changed at any time, also while recording.** Every change is already
logged, and so in the recording, with a timestamp ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)),
so analysis can find and exclude the samples recorded while a value was changing. While recording,
the Cameras and Eyes tabs show a red **Recording** banner as a reminder. **As built:** a drag is one edit:
its start and its final value are logged (`settings.begin_edit`, `settings.end_edit`), the values
between apply live without a line each; the reminder is a red pill above the tab,
*Recording: changes are logged*.

### 5.5 Settings while tracking

**Settings** in the top bar's ☰ menu ([7](#7-always-visible)) opens the Settings window ([4](#4-setup)) from
any screen or tab, in a window of its own that can be moved and resized, also out of the main window,
so the eyes stay in view. Settings that can change only while idle appear disabled, with the
reason; so do those that can't change while recording (the rig's).

### 5.6 The ROI following the eye (draft)

**Status:** decided, 2026-11-14. Drafted; then following changed to a head estimate, the eye's
center on the sensor, recorded in every sample (the PI: "it should move with the head"; "on a basic
pupil tracker that's hard, but in pupil–CR or DPI it's easy"); then the PI answered the eight
questions (Decisions, at the end). The measure is built (2026-11-17, PLUGINS-SPEC 8.12, part 2a:
`eye.center`, `oi/eye/center`; 2026-11-26: inside the slip estimator, `head.slip`, the core step and output are gone), its k and scale from the rig's geometry rather than the typical 1.2;
the following isn't (the PI: slip first). The 3D eye model follows the head with it (parts 2b and 4): the slip, `oi/head/slip` from `head.slip`, and the status bar's *Head moved N mm* ([7](#7-always-visible)).

**Why (the PI):** for high frame rates the ROI is cropped tight around the eye, but the head can
still move a little (a chin rest, a long session). Today the ROI stays where it was set
([5.2](#52-cameras-view)), and an eye that drifts out of it is lost. Following moves the ROI with
the eye, slowly, so the eye stays in the picture. It must be robust: once the eye is lost, nothing
says which way to move.

**Already there:**

- **Every frame says where it was on the sensor** (`FrameInfo::roi`), and recordings keep it with
  every frame: raw recordings in each frame's header, videos in `_frames.tsv` (`roi_x`, `roi_y`,
  [file formats](../file-formats.md)). Measures are always in full-sensor coordinates
  ([SPEC 9.1](SPEC.md#91-image-coordinates-raw-data)), so a moving ROI leaves no jump in the
  traces, live or when a recording is processed again.
- **The Spinnaker source moves the ROI while streaming,** between frames, and reads each frame's
  position from what the camera sends with the frame (chunk data): frames taken during a move are
  labeled with where they really were, not with where the ROI was asked to go.
- **Center eye** moves it once (5.2).

**The eye's center on the sensor (a new measure, `oi/eye/center`; since 2026-11-26 the core works it out inside the slip estimator, `head.slip`, and only a plugin's step gives it as an output):** where the eye's center of
rotation is in the image, in full-sensor px. It moves when the head moves relative to the camera,
not when the eye turns: a head estimate in camera coordinates, in every sample, recorded and sent
like any measure, whether following is on or not.

- **From the pupil and the glints:** when the head moves, the pupil and the glints move alike; when
  the eye turns, the glints move only about half as much as the pupil. In the eye model's default
  eye ([PLUGINS-SPEC 8.5](PLUGINS-SPEC.md#85-the-basic-sets)) the cornea's center is 5.7 mm in front
  of the center of rotation and the pupil 10.4 mm, so the center is the glints plus 1.2 times the
  vector from the pupil to the glints: `center = glints + k × (glints − pupil)`, with
  `k = 5.7 / (10.4 − 5.7) ≈ 1.2` (the rig's light and camera move it a little). A calibration that
  produces an eye model fits k for the subject, which measures the subject's cornea, kept in the
  eye model's shape (the value that keeps the center still across its targets; with no target, a placement by hand,
  [PLUGINS-SPEC 8.8.1](PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)) and keeps it with the calibration;
  until one has run, and with other calibrations, k is the typical 1.2 (decision 8). The glints are their mean, when all the eye's usual
  glints are found (as many as its lights); a sample with one missing has no center, since the mean
  would jump. A small step after the pupil and glint steps, nearly free.
- **From DPI's Purkinje images:** the same idea with P1 and P4, which move together with the head
  and apart when the eye turns. The DPI plugin writes `oi/eye/center` itself, since it knows its P4.
- **From the pupil alone:** no center. Sample by sample, the pupil alone can't tell the head moving
  from the eye turning; following then uses a slow average of the pupil instead (below). Later, the
  eye model could refit the center slowly from the pupil's shape over the last seconds
  ([PLUGINS-SPEC 8](PLUGINS-SPEC.md#8-calibration)).

**Following:**

- **A Follow eye switch under each camera,** beside Center eye (setting `cameras.<N>.follow`, off
  by default). Offered when the camera's source can move the ROI while streaming and reports each
  frame's position (below); greyed otherwise, with the reason. Only on a camera that sees one eye.
  It works while recording: that's when it matters.
- **It follows the head, not the gaze.** The ROI must not chase saccades. So it follows the eye's
  center (above): the median of its last 2 s. Without a center (a pupil-only tracker), it follows
  the median of the pupil's good samples over the last 5 s, which a long look to one side also
  moves (decision 1).
- **It keeps the eye where it was framed.** When following starts (switched on, or after Center eye
  or the arrows move the ROI), it notes, over its averaging time, where its estimate is in the ROI
  (its home) and the room left on each side between what matters in the image and the ROI's edges.
  What matters is the pupil's outline and its glints (for DPI, P1 and P4). The main case is a camera
  zoomed in so far that the pupil barely fits (the PI), so the dead zone comes from that room, not
  from a number: the ROI moves once the estimate has drifted from home by half the room on that
  side (decision 2). A tight framing moves after a few pixels, a loose one rarely. With no room
  (the pupil already touching an edge), following doesn't start, and says why: make the ROI bigger,
  or Center eye.
- **One move, back home:** then the ROI moves once, so that the estimate is back at its home
  (rounded to the camera's own step), and waits at least 1 s before another (decision 3). Fewest
  moves, and no overshoot.
- **It never moves without the eye.** It moves only while its estimate was there for at least 80% of
  its averaging time. A blink, a squint, or a lost pupil or glint holds it still.
- **Losing the eye:** after 1 s without its estimate, following pauses. The ROI stays where it is,
  the camera's tile and the status bar ([7](#7-always-visible)) say *Following paused: eye lost*, and
  an event goes in the recording. It resumes by itself when the estimate is back in that ROI (the
  head usually comes back), or after Center eye. It doesn't search: with a small ROI nothing says
  which way the eye went (decisions 4 and 6).
- **A limit on how far it wanders:** if following has moved the ROI more than its own width or
  height from where it started (switched on, or the last Center eye), it pauses and says so: a
  guard against following something that isn't the pupil (decision 7).
- **How it moves:** through the same settings as the arrows and Center eye
  (`source.<name>.camera<N>.roi.x|y`), so every move is logged in the recording like any change
  ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)), besides each frame's own position. Only
  the position moves, never the size: the frame rate and the video's size stay the same.
- **No cost per frame worth measuring:** the center is a few multiplications per sample; following
  puts one point into a buffer per sample and takes a median a few times a second.

**What a source must do:** move the ROI while streaming (`movable_roi`, as today) and report where
each frame really was (a new capability, `roi_per_frame`). The synthetic and rendered sources do:
they draw each frame with the ROI they report. The Spinnaker source does when the camera sends its
position with each frame, and says so when it opens. A source that only knows where it asked the
ROI to go could label the frames already on their way during a move with the new position, a few
pixels off: following is refused on it.

**Eye regions while following:** 5.2 keeps a drawn region where it was drawn on the sensor when the
ROI moves. While following, that would leave the region behind as the eye moves, so a drawn region
moves with the ROI instead: each frame's region is the drawn one shifted by how far that frame's ROI
has moved since the region was drawn (decision 5). A shadow or an eyelash moves with the head too.
Since each frame carries its ROI, processing the recording again shifts the region the same way.
When following is switched off, the region stays where it last was.

**Testing:**

- **Before hardware:** the rendered eyes (glints from their LEDs, and the true center of rotation)
  and the synthetic source (for the pupil alone) get a slow head drift (the eyes move on the
  sensor, a few px/s), checked against their ground truth:
  - the eye's center stays nearly still across gazes of ±20° (how near: measured on the rendered
    eyes, and stated), and moves one to one with the head;
  - with a pupil that barely fits, a slow drift moves the ROI before the pupil reaches its edge;
  - with no room around the pupil, following doesn't start;
  - each frame's recorded ROI is the one it was drawn with;
  - a drawn eye region moves with the ROI, and the same when the recording is processed again;
  - a calibration that produces an eye model fits k close to the rendered eye's own geometry;
  - the pupil trace in sensor coordinates has no jump at a move;
  - a blink doesn't move the ROI;
  - a drift faster than following pauses it, and it resumes when the eye comes back;
  - a recording made while following, processed again, gives the same pupil and center.
- **On the FLIR cameras:** whether a move drops a frame, and how many frames pass before the new
  position shows in the frames.

**Not included:**

- **The head from another camera or a head tracker,** which would need the cameras' geometry.
- **Correcting gaze for the head moving:** following keeps the eye in the picture; gaze still needs
  the glints (pupil minus corneal reflection) or a head signal. A warning when the eye has moved in
  the camera since calibration, from the same measure, is in the
  [backlog](../roadmap.md#calibration-and-gaze).
- **The eye's distance from the camera** (from two glints' spacing, or the iris size): following
  needs only the image.
- **Cameras that see both eyes.**

**Decisions (the PI, 2026-11-14)**

1. **The averaging:** longer than drafted (1 s, and 2 s without glints): the median of the eye's
   center over the last 2 s; without glints, of the pupil over 5 s.
2. **The dead zone:** from the framing, not a fraction of the ROI or a number of pixels. The PI: "It
   depends how tightly framed the important elements are … The most useful case is for very zoomed
   in cameras where the pupil barely fits." So: half the room left around the pupil and its glints
   when following starts.
3. **The pace:** one move back home, then at least 1 s before another (not 8 px steps, which could
   be bigger than the room).
4. **Eye lost:** pause after 1 s, and resume by itself when the eye is back in the same ROI.
5. **Drawn eye regions while following:** they move with the ROI (not ignored, as drafted).
6. **Searching for a lost eye:** none.
7. **The limit on how far it wanders:** pause past the ROI's own size from where following started.
8. **The 1.2:** fitted during calibration (the PI), for now only by the calibrations that produce an
   eye model; the typical value until one has run, and with other calibrations.

## 6. Monitor

For running the experiment. The traces are large; the cameras are small.

```
┌─────────────┬────────────────────────────────────────────────┐
│             │  Horizontal  ── Left eye ── Right eye          │
│   [cam]     │  ░░ saccade      ▌blink      ▲ "stim on"       │
│             ├────────────────────────────────────────────────┤
│   [cam]     │  Vertical    ── Left eye ── Right eye          │
│             ├────────────────────────────────────────────────┤
│             │  (more panels: torsion, head…)  [+ Add panel]  │
└─────────────┴────────────────────────────────────────────────┘
```

### 6.1 Trace panels

- **One measure per panel, each on its own axis.** Horizontal and vertical position are separate
  panels, never two lines sharing one axis, so each gets a sensible scale. Both eyes share a panel
  (left blue, right orange).
- **Each panel has its own key**, small, in its header: a stroke of each line's color and its name (*Left eye*, *Right
  eye*, *Both eyes*; *Yaw*, *Pitch*, *Roll*; an output's numbers by their fields, *Horizontal
  vergence*). Click one to hide or show it: on every panel with a line of that name, so hiding the
  left eye hides it everywhere. An eye's saccades and blinks stay shaded unless all its lines on
  that panel are hidden. The names and whose each line is come from the engine (`monitor.panels`),
  so a panel of any output gets its key the same way.
- **Colors say whose a line is:** the left eye blue, the right orange (an eye's second number, an
  output's y, lighter), both eyes together white; every other line (the head's angles, a vergence)
  teal, pink and violet in turn, never an eye's color. The accent's lime is for controls, not
  lines.
- **You choose the panels:** add them (*+ Add panel*), and move or remove each from its header
  (up, down, remove). The layout is saved in the profile, so a torsion profile opens with a
  torsion panel.
- **Default panels** for the current built-in profiles: **Horizontal** and **Vertical**.
- **The panels available come from the measures being produced** ([SPEC 10](SPEC.md#10-measures)):
  only what the current pipeline and source provide is offered. Over the versions:

  | Panel | Measure | From |
  |---|---|---|
  | Horizontal position | pupil x, or gaze azimuth once calibrated | pupil stage |
  | Vertical position | pupil y, or gaze elevation | pupil stage |
  | Pupil size | pupil diameter (or area) | pupil stage |
  | Velocity | eye speed, with the saccade threshold drawn | saccade component |
  | Torsion | ocular torsion in the head; *Raw torsion*, as the iris turned in the image | the 3D eye model; the torsion stage |
  | Head | head rotation: yaw, pitch, roll (one line each) | a webcam's face stage; later an IMU or head tracker |
  | Glints | number found, positions | glint stage |
  | Vergence | difference between the eyes | calibration |
  | Retinal motion | retinal displacement, registration quality | retinal stages ([SPEC 22.4](SPEC.md#224-retinal-images)) |
  | Any measure | any output being produced, by its ID: one line per number it has | any stage or component |

  **As built:** the panel kinds are Horizontal and Vertical (the pupil's center in pixels,
  calibrated or not), Pupil size, Velocity (pixels per second from the pupil, no threshold drawn),
  Gaze horizontal and Gaze vertical (degrees, each eye and *Both eyes*: their mean when both are
  measured, a gap when one is lost, the eye's when only one is calibrated, PLUGINS-SPEC 20.3), Torsion (degrees, each eye: the 3D eye model's orientation's
  third angle, `oi/gaze/eye_orientation`, Listing's law and the torsion measured together, as the
  subject sees it) and Head; the torsion measured, *Raw torsion* (`oi/torsion/angle`, the iris
  turned in the image against the reference), vergence and anything else are *Any measure*
  (*Add panel*, *Other outputs*: `oi/torsion/angle`, `oi/gaze/vergence`). There's no Glints or Retinal motion panel.
- **Plugins can add their own panels** ([SPEC 18](SPEC.md#18-user-interface)), for things a line
  plot doesn't show well (a gaze map, a torsion polar plot). *Not built* (PLUGINS-SPEC 10).
- One **time window** for all panels (2, 5, 10, 30 s), with all panels sharing the time axis,
  labeled once under the bottom panel; that panel is taller by it, so every plot is the same
  height.
- **Playing a file, the panels follow the file, not the clock** (the PI, 2026-11-17): 0 is the
  frame shown and the window is the seconds of the file before it. Paused, the plot holds still
  (a setting changed shows on that frame); a seek or the playback bar moves it with the position,
  showing what was processed of that part of the file (played again, the newest): frames more than
  two apart aren't joined by a line, so a part not processed is a gap, and a frame alone between
  gaps (passed while scrolling) is a dot (the PI: "I would rather have gaps" than lines joining a
  few frames); saccades, blinks and events sit at their frames. The
  engine keeps 40 s of the file either side of the frame shown, whenever processed (four times the
  longest window; the PI: "4x that before and after"), so scrolling back over what was played
  shows it at once; ahead of what was played is empty until it plays. Live cameras go by the
  clock as before, the last 10 s kept.
  Each panel scales its own y axis automatically, or to fixed limits set per panel. (*As built:*
  2, 5 or 10 s, the engine keeping about 10.)
- **Each panel's y axis** (the PI, 2026-11-17: "two checks actually, one to fix the range, one to
  fix the zero. Often is nice to have fixed range but zero that moves with the mean/median of the
  data"): two small toggles in its header, by its arrows, **Range** and **Zero**. Neither: it fits
  the data. **Range**: the span shown when it was turned on stays, its middle following the
  median of the data in view (a trace that drifts stays in the panel, at the same scale), with
  **−** and **+** beside it to zoom in and out (×1.5). **Zero**: the middle shown when it was
  turned on stays, the span fitting the data around it. Both: fixed limits. Saved with the
  profile (`monitor.panels` axes), and gone with the panel.
- **Calibrated data.** With a calibration, panels show calibrated gaze in degrees, and raw image
  measures (pupil position in pixels) are never plotted; they're still recorded. Without a
  calibration (today, and while calibrating), panels show image pixels, and the axis says so.
  *Not built:* nothing switches when a calibration exists; gaze has its own panels, which a
  profile or *Add panel* adds.

### 6.2 Events and cameras

- **Events on every panel:** saccades and blinks from the analysis components
  ([SPEC 12.5](SPEC.md#125-analysis-components)) as shaded spans; events sent by other programs (for
  example the stimulus program, through the remote API) as ticks with their text.
- **Camera thumbnails** with their overlays, to glance at, on the left of the traces (the eyes
  first, as in reading), each labelled with what its camera sees (*Left eye*, *Right eye*), in two
  or three columns when one doesn't fit. Clicking one opens Eyes.
  Calibrate shows the same, on its right, after the procedures and the gaze.
- **The head, under the eye images** (the PI, 2026-11-17: "a small head pose display… Maybe that's
  weird but I think it will be useful"; first beside the eyes in the Eyes tab, then "better in the
  monitor… more consistent"), when a step gives the head's pose (`oi/head/orientation`: the setup's
  head step, `head.sensor` from a headset or a face camera, or `head.fixed` in a chin rest). Side by side: the head in 3D turned by its pose (seen from in front, a
  little to its right and above, its left on our right as the eye images; its eyes in their
  colors, its nose; a collar under it that doesn't turn), and its pitch and roll as a dot in a
  bullseye with rings at 10°, 20° and 30° (chin up is up; right ear down is to our left, as the
  head beside it tips; past 30° a hollow dot on the edge); under them, yaw, pitch and roll, and
  above, which step measures it. **Relative to what:** the head in the world (since 2026-11-17,
  [PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), part 3): a
  headset's turn from its heading at rest with its tracking's pitch and roll (gravity's, as the PI
  chose them over a gravity output); with a face camera or a chin rest, facing the screen squarely
  is zero; its tooltip says so.
- **No settings, and no event marking, in Monitor.** The interface doesn't add events by hand;
  events come from programs, through the remote API.

## 7. Always visible

- **Top bar:** the state (Idle, Tracking, Recording, Error); **Start/Stop**; **Calibrate/Stop
  calibrating** (2026-11-22: the first calibration's procedure that shows several targets, *Start
  calibration*, greyed with why when it can't run, also while recording); **Record/Stop recording** with the elapsed time; **participant** and **session** boxes (the recording's folder
  is `participant_session_date-time`, empty parts left out; both are saved with it, setting
  `recording.participant`); the live rate and latency; and a **☰ menu**. While tracking, the
  profile and source are shown as plain text (not controls). **As built:** the state also says
  Starting…, Paused, Calibrating and Stopping…; and **Record** carries the disk check
  ([SPEC 15.5](SPEC.md#155-checks-and-warnings), `recording.check`): a red or amber badge with the
  problems on hover, and a chip beside it (*Slow disk*, *N min of disk left*).
- **☰ menu**, from every screen and tab: **Settings…** (opens at Profile, on its Data pipeline,
  [13.1](#131-the-tabs)), **Open recordings folder** (in Finder or Explorer, made first if nothing
  was recorded yet; on the engine's computer only; the PI, 2026-11-16: "easier to open the data
  folder directly"), **Plugins help…**, **Log…**, **Latency test…** ([SPEC 17.2](SPEC.md#172-built-in-latency-test)),
  camera calibration (later), **Details**, **About OpenIris 2…** (the version and exact build,
  [SPEC 5.1](SPEC.md#51-version-numbers), with **Copy** for bug reports). Each opens its own window. The
  window title carries the build too.
- **Quitting with unsaved changes:** closing the window (or Cmd+Q) with changes since the profile
  was loaded or saved asks first: what changed, then **Save "<profile>"** (or, for a built-in
  profile, a name and **Save as new profile**), **Quit without saving**, **Cancel**. The session's
  name and participant don't count as changes.
- **Log** (☰ menu): this run's log ([SPEC 19.1](SPEC.md#191-log)): the last 1000 lines, newest
  at the bottom, monospace, following new lines while scrolled to the end; warnings amber, errors
  and crash reports red. A filter box, *Warnings and errors only*, **Copy all** (the lines shown)
  and **Open log folder** (reveals the file in Finder or Explorer). It reads `recent_log_lines`
  four times a second while open, once a second otherwise (for the badge).
- **Plugins help** (in the ☰ menu): the core and every plugin found, on or off, each with its
  components ([PLUGINS-SPEC 18.1](PLUGINS-SPEC.md#181-the-words)): the core first, then the
  plugins by name; under each, its components by kind in the order frames go through them, the
  kind faint at the right, the ones in use marked; an off plugin's aren't loaded, so it says
  *Off on this computer*, and what the catalog doesn't describe yet (sources, file readers) is
  named by ID. It opens at **About plugins and components**: what a plugin and a component are,
  the order a frame goes through the kinds (source, whole-frame stages, eye stages, calibration,
  analysis, then the recording, remote clients and the screen), and what each kind is. A
  plugin's header opens its page: its title, ID, on or off, shipped or added, version and line,
  and its components by kind (an off one's, by ID, with where to turn it on). A kind's page (from
  the overview or *What's this?*): what it is, its components that are on with their plugins, and
  for developers the interface. The descriptions are `component_kinds()` (also in `components.describe`).
  For the selected component: its kind (*What's this?* opens the kind's page), the plugin it's
  from (opens its page), what it does (for users), what it **reads** (required or used when
  present) and **produces**, its settings (default, units, per
  eye, in Eyes, idle only), and, collapsed, how it works (for developers), the two levels of
  PLUGINS-SPEC 10.2. Clicking an output shows its definition (from `docs/outputs/`, compiled into the
  app; *as built,* the engine's, `outputs.describe`, [ENGINE-SPEC 5.7](ENGINE-SPEC.md#57-plugins-outputs-source-and-cameras)).
  The data is `describe_components()`, also the remote command `components.describe` (*as built,* the
  app reads the command).
- **Status bar:** latency (99.9th percentile), dropped frames, processing time, remote clients,
  each with a colored dot; *Details* opens the engine statistics and the event log. When an error
  has been logged since the Log window was last open, a red **Error · see the log** item (the
  error on hover) opens it. The bars stay part of the main window (they never become windows of
  their own when several viewports are on). **As built,** it also shows the source, frames lost
  with their cause, *Live: skipping N %* and *Not recorded: N*; while recording the disk (*Disk: N
  min left*, *Recording falling behind*, *Videos not saved*); connected to another engine, its
  address, or in red *Connection lost: host, reconnecting*. Remote clients show only while
  JSON-RPC is open. With the slip step measuring it, *Head moved N mm* (*Cameras slipped N mm* with the eyes'
  cameras fixed to the head): how far the eye that moved
  most has moved since calibration (`oi/head/slip`, [PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head),
  parts 2b and 4), the move and the roll on hover; amber, *calibrate again*, beyond the slip step's
  `range`.
- **Notices** appear briefly in a corner; errors stay longer. No dialogs block the screen while
  tracking. **As built,** one does: when the disk check fails, Record asks first (*Record
  anyway?*). **[open]** Keep that one dialog, or make it a notice and a refusal?

## 8. Changes to the core

The interface needs three things the core doesn't have yet. All of them are useful remotely too.
(*Built,* all three: per-eye settings, previews, panels in profiles.)

### 8.1 Per-eye settings

Today a setting such as `pipeline.pupil.threshold` has one value for both eyes. Subject parameters
need one value per eye.

- A setting is declared **per eye** once. It then holds two values, addressed as
  `pipeline.pupil.threshold.left` and `pipeline.pupil.threshold.right` in the interface, profiles,
  the remote API and the logs.
- Setting the bare path (`pipeline.pupil.threshold`) sets both eyes, for a script that doesn't
  need them apart.
- A stage reads the value for the eye it is processing, from the same per-frame snapshot as
  everything else ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)).
- **An eye seen by several cameras** (2026-11-10): each of its other cameras' images has its
  own value, `pipeline.pupil.threshold.left_2`, `.left_3`… (numbered among the eye's images, as
  the samples' columns are), made when the step is declared for that image and starting at the
  eye's first image's value. The bare path still sets them all. Any per-eye setting a step
  declares gets them: the steps don't change, each image's copy of a step reads its own.
- The eye region (`eyes.<eye>.x` …) is per eye already, but can change only while idle. It must
  become **dynamic** (change while tracking), so it can be dragged in the Cameras view. (*Built:*
  dynamic, and one rectangle, [13.3](#133-setting-controls).)

### 8.2 Subject parameters

A setting is a subject parameter when it declares a **preview**: what the interface draws on the
eye's image while the setting is hovered or changed ([5.3](#53-subject-parameters)). That's all it
takes (the PI, 2026-11-14): Eyes is for tuning while watching the eye, so a setting with
something to show there is one, and a setting with nothing to show isn't. (There used to be a
separate *role*, subject or advanced, which could disagree with the preview; it's gone.) A new step
brings its own subject parameters, and their previews, without any change to the interface.

**Only while adjusting** (the PI, 2026-11-14): a preview is drawn only while its setting is in use.
What's drawn all the time is the tracking itself, not a setting: what the steps found. Each step
declares its own **overlay**, marks made from its outputs (a spot, a cross, a contour, an ellipse,
an outline, a square, the 3D eye model), drawn in the order the steps run, one over the other; a step may have none
([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare), built 2026-11-14): the pupil's
outline and center, the glints, DPI's P1 and P4, labelled; a webcam's iris and eyelids, and its
face; the 3D eye model where it has the eye on each frame, as its parts in 3D (the
PI, 2026-11-21: "the cornea spheres, the iris plane, and the globe sphere … not too crowded, but
with some 3D feeling"; "thinner lines without outlines and maybe more lines"), a mark of its own,
the model with its pose, worked out where it's drawn and never data (the PI: "it is never data"),
in fine lines with no shadow: the globe's outline and a grid fixed in the eye on the white of the
eye, every 15°, which bends as the eye turns and turns with its torsion; the cornea's cap, the same
grid twice as sparse, in dots, each of its lines going on from one of the globe's; the iris's edge
on its own plane behind the limbus, as the cornea shows it, in faint dots where it's hidden; the
pupil's axis from the pupil to the cornea's apex, longer the more the eye turns from the camera; no
center ("not useful"). The glints and P1 in violet ("that yellow does not pop enough"). In the eye
views the marks stay on the image ("in the eyes view let's not draw outside the frame of the
image"). The marks go wherever an eye's image is drawn: an eye's crop, a Monitor thumbnail, the eye image a
step resampled from a tilted square (the marks follow the square); not the Cameras view, which
shows the frames as the cameras give them, with only the eye regions (the PI, 2026-11-17: "the
cameras view should not have overlays"). What a step didn't find is said by its marks too ("Pupil not found", "Iris not found", "No
face"), not by the interface; a step may say nothing (torsion, the PI 2026-11-17: no *Torsion not measured* on the eye).

**Chosen, saved with the profile** (the PI, 2026-11-23): the Eyes view has an *Overlays* button, whose
popup has a check for each step's overlay (the pupil, the glints, the 3D eye model...), to hide what
it draws on the eye images, and one for each subject parameter's preview, to keep it drawn and not
only while it's adjusted. Both are settings the interface declares, `ui.overlays_hidden` (step IDs) and
`ui.previews_pinned` (subject parameters), lists of names, so the profile saves them like `ui.eye_order`.
*Scale* is the first of those checks: a bar 5 mm long at the pupil's distance, as the rig gives the pixel's size,
subtle, at the bottom left of the eye images, the Cameras view's and the Monitor's thumbnails (the PI,
2026-11-24); left out when the rig doesn't say or the bar wouldn't fit.

A preview is one of a few
primitives with parameters, so a stage describes its own preview and the interface draws it
without knowing the stage:

- **Tint** the pixels a gray level selects: *below* it, *above* it (at least as bright), or in a
  *band* of some half-width around it. The level and the width are each this setting or another
  one: the pupil's smoothing tints what `pipeline.pupil.threshold` selects. A
  tint can also name a smoothing setting (a binomial kernel's radius) when its step smooths the
  image before the threshold: the interface smooths the image the same way first, so the tint
  shows what the step sees (the pupil's threshold and smoothing: `pipeline.pupil.blur`, per eye
  and read for the eye shown).
- **Circle:** the setting as a circle's radius, diameter or area.
- **Range:** the smallest and largest circles of a range set by two settings, each a radius,
  diameter or area. The end being changed is bold, the other faint.
- **Zoom** (2026-11-26; the PI: *"the overlay for this is a zoomed in version of the box that contains p4 drawn in a corner of the eye image"*): a
  window of the image around a place, magnified in the corner of the image farthest from it, one pixel a square (nearest, not smoothed), with its place
  boxed on the image. The place is a point output the preview names (P4), else a second one (where P4 should be, on a frame that has none: when the level is
  most wanted); no place, nothing is drawn. The pixels above a level are tinted, the level a number a step gives for the frame (`dpi/p4`'s `level`), read from
  the sample, not worked out in the interface, so a level that follows the frame's brightness is drawn as the step used it; the pixels the step leaves out of
  its search are veiled blue (the PI: *"it would be nice if it highlighted the excluded pixels within the square"*), from what the preview names: beyond an
  ellipse an output gives (the pupil's) shrunk by a setting, and within a setting's radius of a point output's first point (P1's), the two settings the step
  searches by; the image is smoothed as the
  step smooths it (the preview's smoothing setting), and the level is printed in the window, with, above it, the text of a label field of the same output
  when it is set (P4's `why`: why no P4 was found). The window's size is given in mm at the eye
  (half its side, 0.75 mm for P4), at the rig's scale; its size on the screen, 30 % of the image's shorter side. A tint can't do this
  one's job: its level is a setting, and P4's moves with the frame's mean.

Circles are centered on a point output the preview names (`oi/pupil/center`), and not drawn while
it isn't measured (a circle around a place means nothing elsewhere); one that names none is
centered on the image. Other settings are named by their full path, or a sibling by its last part (`threshold`,
from `pipeline.pupil.blur`); a per-eye one by its base path, read for the eye shown. Each
preview has a color. The component catalog (`components.describe`, the Help) lists every setting's
preview, so a remote client can draw it too, on the eye images it can ask for (`remote.subscribe`
`images`, [remote.md](../remote.md#eye-images)) with the sample of the same frame.

Shorthands name the common ones: *threshold-below*, *threshold-above*, *edge-band* (around the
sibling `threshold`). (*iris-diameter*, a circle to match to the iris's edge, went with the
typed-in iris size: [PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), decision 4; *size-min* and
*size-max*, the pupil's size range, went with its largest radius: the largest pupil is the iris.)

Previews are drawn from settings, and only while one is in use; overlays are drawn from outputs, all
the time ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)). They are the same
kind of drawing, and should share their primitives. (*Not yet:* the app draws them apart.)

### 8.3 Profiles choose the Monitor panels

A profile lists its Monitor panels:

```json
"monitor": { "panels": ["horizontal", "vertical", "oi/torsion/angle"] }
```

A panel is one of the kinds ([6.1](#61-trace-panels)) or any output's ID.

The Eyes tab's subject parameters are the steps': a profile used to add or hide some
(`"adjust": {"add": […], "hide": […]}`). That's gone (the PI, 2026-11-14): the built-in profiles only
hid settings of steps they don't have, which never show anyway, and added a webcam's face score,
blink ratio and field of view, and SAM's runtime, which have nothing to show on the eye while they
change, so they aren't subject parameters (the PI): they're in the Settings view, and under the eyes
with *Show all settings*. A profile with `"adjust"` is refused, with the reason. A retinal profile's steps bring their own registration parameters (*no retinal steps yet*).
(The refusal is the one place the core still knows the old key; with no backward compatibility,
such a profile could just as well have the key ignored, as other unknown keys are.)

## 9. Look and interaction

What the current interface already does, kept as rules:

- Dark theme with one accent color for anything interactive; red only for recording and
  errors; amber for warnings. Colors are never the only signal: each colored dot has text.
  (*As built,* green marks good states too: Tracking, Done, a fitted model; the Data pipeline
  gives calibration (violet) and each sink a color of its own.)
- **The OpenIris logo's colors** (the PI, 2026-11-16: "brand it more like the open iris logo, dark
  theme probably still ok… use the green instead of the blue, also use the logo"): the accent is
  the logo's lime iris (`#D7DF23`), with dark text on it; the grays lean to its warm black
  (`#231F20`) rather than blue. The logo itself, drawn from its SVG's shapes (the eye, the lime
  iris, the pupil, the red tracking cross), is at the left of the top bar, as it's the app's icon.
  The eyes keep their own colors (left blue, right orange), and the head's angles theirs.
- Embedded fonts, sharp on high-DPI screens; numbers in a monospace font (*as built,* in tables,
  the event log and the frame counter; slider values are in Roboto).
- **Group headers in lists** ("Built in", "Yours", "Can be added", the kinds of components) look the same
  everywhere: flush left (never indented like an item), small spaced capitals in full-strength
  text, a rule across the rest of the row, space above. Never dim text that reads like an item.
  (*As built,* the Settings view's groups are bars that open and close, 13.2.)
- **Keyboard:** Enter starts and stops tracking, R starts and stops recording, Space pauses
  videos, the arrow keys step one frame. Nothing else: tabs and views switch by clicking, and
  there is no key for events. Space and the arrows do nothing to a file that is being reprocessed,
  or that plays on another computer's engine. **As built:** when no file plays, Space starts and
  stops tracking too, as Enter does; and the arrows move a slider that was just clicked (13.3).
  **[open]** Should Space start and stop tracking?
- **The playback bar** (under the tabs while a file plays): back, play or pause, forward, the
  position slider and the frame counter. While reprocessing it is a progress bar ("Reprocessing:
  1234 of 5000 frames"), without controls; a remote window shows the same bar, "Playing on the
  engine's computer" (SPEC 16.5, 16.6). **Reprocess** at its right end (built 2026-11-11): the
  whole file again, with the settings and the calibration in effect now, then back to the frame it
  was on, paused ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar));
  greyed while recording. **Every Reprocess asks first** (here, in Setup and in the source's card):
  a dialog says what it will do (frames, steps, calibration, where the new session goes), with
  **Reprocess** and **Cancel**.
- Videos and recording folders can be dropped on the window.
- **Every path field has a folder button** after it that opens the system's dialog to choose a
  folder or a file: the recording and video fields of Play and Process, and any setting declared as
  a folder or a file (`path_kind`, ENGINE-SPEC 5.5), whose dialog shows only the file types it
  declares. Only when the engine runs in this app: an engine elsewhere opens paths on its own
  computer. A Linux build without GTK 3 has no dialog, and no buttons.
- Slow work (loading videos) runs in the background, with a message; the window never freezes.
- Every control has a tooltip: what it does, its units, its default, and its setting path. (*As
  built,* a setting's: its help, units, the profile's value when it differs, and its path; not
  its default.)

## 10. Decisions

| Date | Decision |
|---|---|
| 2026-11-08 | The interface follows the session: **Setup** only while idle, then **Adjust** and **Monitor** as two tabs while tracking. Profile and source controls are gone while tracking. |
| 2026-11-08 | Tabs switch freely at any time; recording doesn't switch them. Starting tracking opens Adjust · Eyes. |
| 2026-11-08 | Adjust has two views: **Eyes** (default; one panel per eye, its region only, no zoom) and **Cameras** (whole frames: eye assignment and regions, camera settings, non-eye cameras, rig check). |
| 2026-11-08 | In Eyes, the eyes are shown as if looking at the subject: right eye on the left of the screen. |
| 2026-11-08 | Subject parameters are **independent per eye**, with a *copy to the other eye* button. For the current stages: pupil threshold, pupil softness, pupil size range, glint threshold. |
| 2026-11-08 | Pipeline stages declare which parameters are subject parameters; profiles can add or hide some. (Profiles no longer can: 2026-11-14.) |
| 2026-11-08 | Subject parameters can be changed while recording; changes are logged; a banner reminds you that you're recording. |
| 2026-11-08 | The full settings list opens in a separate, movable *Advanced settings* window from Adjust (and is in Setup), not a drawer: the eyes must stay visible. (One Settings window since: below.) |
| 2026-11-08 | Monitor shows trace panels, events on them, and camera thumbnails. |
| 2026-11-08 | One measure per trace panel, each on its own axis (horizontal and vertical separate). Panels are chosen from the measures available (torsion, head, velocity…), plugins can add panels, and the layout is saved in the profile. Default: Horizontal and Vertical. |
| 2026-11-08 | No data-quality indicator: it depends too much on the pipeline, and the traces already show lost tracking. |
| 2026-11-08 | No event marking by hand in the interface; events come from programs through the remote API. |
| 2026-11-08 | No keyboard shortcuts for tabs and views. |
| 2026-11-08 | Calibration, once designed, is a third tab: Adjust · Calibrate · Monitor. (Built as Adjust · Monitor · Calibrate, the row below; since 2026-11-15 four tabs, the last row.) |
| 2026-11-08 | The Cameras view shows each sensor with its hardware ROI, exposure and gain; the synthetic cameras simulate them. |
| 2026-11-08 | Profiles and Advanced settings merge into one **Settings** window with tabs: **Profile** (load, save, save as, rename, delete; editing = load, change, Save), **OpenIris** (the plugins in use: source, pipeline stages, analysis; then OpenIris's own settings), **Plugins** (each plugin's settings, titled by plugin). (Tabs superseded: 2026-11-14.) |
| 2026-11-08 | The Settings tabs follow the data: **Profile · Hardware · Tracking · Calibration · Analysis · Recording · System**. Each step's tab has the plugin choice for that step and its settings (replacing the OpenIris / Plugins split, which wasn't intuitive). (Superseded: 2026-11-14.) |
| 2026-11-08 | Webcams: the Eyes view shows the head-following eye images with iris and eyelids; the Cameras view draws the face, its search square and the eye squares; Monitor has a Head panel (yaw, pitch, roll). Settings that aren't per eye appear once below both eyes. (Since 2026-11-14 a face step's settings aren't subject parameters: 5.1.) |
| 2026-11-08 | A **Plugins help** window (Tools) lists every plugin with what it reads, produces and its settings; outputs open their definitions. (In the ☰ menu; it lists the plugins that are on.) |
| 2026-11-08 | Only the settings of what's in use are shown: the current source and its cameras, the pipeline stages in use, the analysis plugins that run. Others keep their values but stay out of sight. |
| 2026-11-08 | The last profile loaded is remembered and loaded again at start (app preferences, not a profile). |
| 2026-11-08 | **Settings** is reachable from any screen or tab; it reopens at the tab last used. (It opens at Profiles since 2026-11-14.) |
| 2026-11-08 | General rule: **hardware is opened only when Start is pressed**, never when a profile or source is chosen; starting shows a waiting indicator. |
| 2026-11-08 | The samples file has columns only for outputs the pipeline produces and the record list keeps (no columns of NaN for what nothing measures). |
| 2026-11-08 | A recording's files are separate sinks: Samples file, Events file, Camera videos. Each sink box says what it amounts to (outputs and columns; event types; cameras). |
| 2026-11-08 | **What a recording keeps** is chosen per output: switches in Recording's card, and its red dot on each output (filled kept, ring not). Only kept outputs get columns; timing, events and models always are. Saved with the profile as `record.outputs`. |
| 2026-11-09 | **About OpenIris 2** in the ☰ menu: version, build (commit, and a warning when built with uncommitted changes), platform, log file, and **Copy** ("OpenIris 2 0.1.0+b427aaf (macOS arm64)"). The window title shows the build. |
| 2026-11-09 | **FLIR cameras** (Spinnaker) is a source in the dropdown, next to Webcam: disabled with "needs the Spinnaker SDK" in builds without it; its card lists the connected cameras on demand (*Look for cameras*, only while stopped). The Cameras view shows each FLIR camera's input line 0 (high/low) to check a sync signal. (Since 2026-11-11 every plugin's source is listed as it describes itself, *Teledyne cameras*, with *Look for devices*: PLUGINS-SPEC 21.11.) |
| 2026-11-08 | A live camera never "ends": a failed read is retried, and only 5 s without frames is an error (a webcam read dropped once used to stop tracking as "all frames processed"). The **Eye regions** settings (each eye's region by hand) are hidden when a step finds the eyes every frame. |
| 2026-11-08 | **Fixed values are plugins**: what a setup doesn't measure comes from a step's settings, so what depends on it works. *Head fixed* (whole-frame step: the pose and distance set, for a chin rest) and *Gaze (fixed gain)* (calibration: pixels per degree and one look at the center). Later: a typed model, fixed eye regions. (*Gaze (fixed gain)* is gone: one target and a model from the start, 2026-11-11, PLUGINS-SPEC 8.8.) |
| 2026-11-08 | While tracking, the Data pipeline tab says steps and the source change when stopped (their controls were greyed without a reason). Settings read at start are only greyed while tracking, no tag (tried "at Start" tags: redundant). Remote control's are tagged **after restart**. Steps still change only while stopped (swapping them between frames was considered and left for later). |
| 2026-11-08 | **Sources have contracts too**, built from their cameras and what each sees; the diagram draws only declared outputs (the source box used to list whatever the steps read, so synthetic eyes under a webcam pipeline claimed a whole frame). Images, timing, eye regions and targets have output definitions; Monitor panels name the output they plot; Camera videos take only the source's frames. |
| 2026-11-08 | Quitting with changes not saved in the profile asks to save them (built-in profiles: as a new profile). Built-in profiles stay read-only. |
| 2026-11-08 | Eye step cards have a **Remove this step** button like the other cards; the plugin shows as **Plugin**, a dropdown only when another plugin can do the step (was "Done by", with Remove hidden in it). The gaze calibration's procedure is **Fit gaze model** (was "Gaze grid" / "9-point gaze"). (Now *Calibrate, 1 target* and *Calibrate, N targets*: PLUGINS-SPEC 8.8.) |
| 2026-11-08 | The first Settings tab is **Profiles** (was Main). The ☰ menu has one **Settings…** entry; no separate Profiles… (it opened the same window). |
| 2026-11-08 | Settings tabs: **Main · Data pipeline · System** (Recording merged into System). Camera videos are a sink of their own, consuming the frames. Group headers in lists have one style (UI-SPEC 9): indented, dim headers read like items. (Superseded: 2026-11-14.) |
| 2026-11-08 | Sinks (recording, Monitor, remote clients) are boxes at the end of the pipeline, color coded, without lines: each output carries a dot per sink that takes it. The pupil contour counts as recorded when shapes are recorded. |
| 2026-11-11 | The samples file's dot is only on what's a column in every sample (the PI: "is not obvious what is recorded every sample and what is fixed output"). Models and the rig have none: a recording keeps a model when it's fitted (in the session's file, as an event), and the rig with its settings; hovering one says so. The *Target display* box folds into *Rig*. |
| 2026-11-08 | Settings tabs: **Main · Data pipeline · Recording · System**. Sources and processing are one **Data pipeline** tab: the diagram on the left, the selected box's card at the side (clicking used to scroll to the card, which was disorienting). Sources are boxes too; Add a step lists them (several sources, such as a head sensor, later). The Settings window opens larger (up to 1320 points wide). (Tabs superseded: 2026-11-14.) |
| 2026-11-08 | The source is **one dropdown** (each source with a line saying what it is, unavailable ones greyed with why), then the chosen source's own settings: the webcam's camera, width, height and frame rate are settings (`source.webcam.*`), read when Start opens it. A long list of sources stays one line. |
| 2026-11-08 | Calibration targets must fit the target screen: the Calibrate tab shows its reach in degrees, warns and offers to fit the targets; during a procedure only Esc works. (A user's 9-point run on a laptop went off the top of the screen, and Space stopped tracking.) |
| 2026-11-08 | A **Log** window (☰ menu) shows this run's log with a filter, warnings and errors only, Copy all and Open log folder; a red status-bar item appears when an error was logged since the window was last open. |
| 2026-11-08 | **Calibrate** is a third tab of the main window (Adjust · Monitor · Calibrate): the procedures of the calibration plugins in use (Run, progress, Stop, result), the models in effect (source, time, error, reset), the screen the targets go on, and the gaze over the targets. Targets show full screen on a second screen if there is one; Esc stops. The Calibration tab of Settings is gone: calibration plugins are Tracking steps. (Calibration plugins are added in Data pipeline, and their settings are in Tracking, since 2026-11-14; the screens are this computer's: presenters aren't built, 12.) |
| 2026-11-08 | Calibration is plugins too: procedures (started and stopped) read tracking outputs and write **models**; the plugin's every-frame part writes **calibrated data**; any stage may read a model (torsion: the eye model and a reference image), always as last fitted. The diagram shows procedures in a second lane, *during calibration*, with dashed model lines going up. Analysis plugins are ordinary steps (no Analysis tab). |
| 2026-11-08 | The Tracking tab opens with a **data flow diagram** of the plugins in use, drawn from their declared inputs and outputs: a view to read and click, not an editor (connections follow from the IDs). Recorded outputs are marked, missing inputs warned. **Adding a step** is a separate card that lists what can be added and, greyed, what can't yet and why. (That tab is Data pipeline now; *Tracking* names the settings list since 2026-11-14.) |
| 2026-11-08 | The Tracking tab shows the pipeline as **steps** (cards: what it does, the plugin doing it, its settings) instead of slots, IDs and separate settings sections, which weren't understandable. (Data pipeline now.) |
| 2026-11-08 | The top bar gets **participant** and **session** boxes; recording folders are `participant_session_time`. Settings and Tools merge into one **☰ menu** at the right end, to keep the bar compact. |
| 2026-11-08 | Every setting row has a small **reset** button (a circular arrow) at its end, shown only when the value differs from the profile's (or the default); ROI width and height reset to the full sensor. Right-click still resets too. |
| 2026-11-08 | The start screen has **only the profile** and Start; the source and all settings are in the Advanced window, profiles in their own **Profiles** window (load, save as, rename, delete). (One Settings window since: the rows above.) |
| 2026-11-08 | Floating windows (Advanced settings, Profiles, Details, Latency test) can be moved **out of the main window**, onto another screen (Dear ImGui's docking build, multi-viewports). (Now Settings, Plugins help, Log, Details, Latency test and About.) |
| 2026-11-08 | Each camera says what it **sees** (left eye, right eye, both eyes, scene, retina, nothing, or a plugin's view), instead of each eye naming its camera: more general. |
| 2026-11-08 | The hardware ROI isn't dragged (what's outside it is invisible): arrow buttons with a step, size sliders, Full sensor, and a generic **Center eye**. Each camera source decides how to find the eye; one that can uses a full-sensor frame. |
| 2026-11-08 | Occasional procedures go in a **Tools** menu, each in its own window: the latency test now, camera calibration later. (The ☰ menu: the row on the top bar.) |
| 2026-11-08 | With a calibration, Monitor shows calibrated data only; raw pixels only when there's no calibration. (Not built: 6.1.) |
| 2026-11-09 | The hardware ROI and the eye regions stay separate, for one camera per eye or one for both: the ROI is the camera's, fixed for consistent videos and frame rate; an eye region is where the eye steps look within it (separating the eyes, leaving out a shadow). Regions are drawn on the sensor and cut to what the camera sends; automatic ones are all of it, or its halves. |
| 2026-11-09 | The target display moves from the source's card to calibration: a *Target display* box in the during-calibration lane, feeding the procedures' target positions. It's what the subject looks at (a model, PLUGINS-SPEC 8.5), not a source. (Folded into Rig, 2026-11-11.) |
| 2026-11-09 | The tracker runs as a library independent of the interface (the engine); the interface is a client that controls it in the same process or over the remote API, through one interface, and never reaches into the tracker: everything it shows is a command or a notification (the design: [ENGINE-SPEC](ENGINE-SPEC.md)). Several interfaces can control one engine at once, often one on the tracking computer and one remote. |
| 2026-11-09 | Trace panels plot the output they name, not a fixed set of measures: the engine's trace history keeps the panels' columns, so any output can be traced, and a remote interface gets the same traces (ENGINE-SPEC 5.10). *+ Add panel* also offers every other measure being produced. |
| 2026-11-09 | Calibration targets are shown on the tracking computer, on a remote interface's computer, or by a separate program ([12](#12-calibrate), ENGINE-SPEC 5.11). |
| 2026-11-09 | Videos and recordings play **in place of the cameras**, not as a source of the profile: the source's card opens them (one video per camera; a recording with this profile's steps or its own, *As recorded*), and Setup and the card say what plays, with **Reprocess** and **Back to the cameras**. While reprocessing, the playback bar is a progress bar; on a file, Calibrate's procedures don't run; a remote window can't open or control files ([SPEC 16](SPEC.md#16-offline-processing)). (On a file, *Calibrate, 1 target* and *on the reference tracker* run: 12.) |
| 2026-11-10 | The Data pipeline shows **steps and connections** ([PLUGINS-SPEC 18](PLUGINS-SPEC.md#18-steps-and-connections)): boxes are steps, in the order they run, and lines are the connections. A step's card has its **Plugin** (another of the same kind that produces some of the same outputs can take its place), its **Inputs** with the step each comes from (a menu when several could, *None* for an optional one), **Read by** and **Remove this step**. **Add a step** lists every plugin not in use: P1 couldn't be added while the blob finder held the glints slot. Slots and their titles are gone. (*Add a step* became the Add card by kind, 2026-11-14: 13.4.) |
| 2026-11-10 | **Calibration gets a band of its own** in the Data pipeline, between *every frame* and *after each sample*, in its own color: its every-frame step and its procedures together. **Boxes say what they run on**: the source its cameras, an eye step how many images, a calibration which eyes. |
| 2026-11-11 | **A Rig tab in Settings, before Data pipeline** (the PI): the rig drawn in 3D (cameras, eyes, head, lights, screen) with its measurements, a card to edit each part's numbers, and *Calibrate the cameras…*, where the camera calibration tool opens (not Tools). Not built. (*Built* 2026-11-11, but *Calibrate the cameras…*: the tool is the ☰ menu's greyed *Camera calibration*, later.) |
| 2026-11-11 | **One box per calibration in the Data pipeline** (the PI): its procedures (*1 target*, *grid*) are named inside it, not boxes of their own; they read the same signals and write the same model, so separate boxes only drew the same lines twice. Calibrate keeps a Run for each. Revised the same day (the PI): the procedures together, but apart from what gives calibrated data, which runs every frame: **two boxes per calibration**, the every-frame step and, dashed under it, one box that fits its model (its procedures named in it, the models it makes among its outputs with their state, the targets from *Target display*). |
| 2026-11-11 | **Calibrate shows the eyes,** small, as Monitor's camera thumbnails, to see the pupil is found while the subject looks at the targets (the PI). Both lay them out in two or three columns when one doesn't fit. |
| 2026-11-11 | **Path fields get a folder button** (the PI) that opens the system's dialog (nativefiledialog-extended: macOS, Windows, Linux with GTK 3). A setting says it is a path by its declaration (`declare_folder`, `declare_file` with its file types), not by its name. |
| 2026-11-14 | **Rig: every camera's view together** under the drawing, as if facing the subject, a row per eye when they don't fit in one; clicking one shows its card (the PI: they were one per card). A rig number's reset goes back to the source's number; the buttons that reset a whole camera (*Back to the source's*) are gone. In the Data pipeline, the source's card has open rows (no sections, no search of its own), and **Remove this step** is a button at the card's end. System's groups are always open. Every setting row has its reset at its end (the PI). All settings and System in two columns when the window is wide enough (the PI). |
| 2026-11-14 | **Each step declares its overlay** (the PI): marks from its outputs (spot, cross, contour, ellipse), drawn in the order the steps run, one over the other; the interface no longer knows which outputs to draw. DPI's P1 and P4 show, labelled. A setting's preview is drawn only while it's adjusted. |
| 2026-11-14 | **A webcam's iris, eyelids and face are declared marks too** (the PI: "Yes, do it"): marks follow a resampled view's tilted square; two new kinds, an outline and a square; a mark can name the camera its frame output is on, a number written after its label (the face's score) and the words when it's not found. The interface's own drawing of them, and of "not found", is gone. The Cameras view draws every step's marks on the whole sensor. |
| 2026-11-14 | The tab first called *All settings* is **Tracking** (the PI): Profiles · Plugins · System · Tracking · Rig · Data pipeline. |
| 2026-11-14 | **Profiles no longer choose the Adjust set** (the PI): the subject parameters are the settings that declare a **preview** (something to draw on the eye while they change; the role is gone), drawn only while adjusted; a webcam's face score and blink ratio have none, so they aren't in Adjust; the steps declare the labels. **Show all settings** in Adjust · Eyes shows every setting of the tracking steps under the eyes. All settings: **Rig** is one group (the source, the cameras, the eyes and lights, the screen), the tracking and analysis steps apart, System not there; the lights are a list of points. |
| 2026-11-14 | **Settings for anyone** (the PI; built, [13](#13-settings-for-anyone)): the tabs become **Profiles · Plugins · System · All settings · Rig · Data pipeline**, the graphical tools last, mostly for experts; *All settings* is for anyone, with a search, and a camera's rig numbers are in its block there. Settings opens at Profiles (was: the tab last used). The Add card has Sources and Sinks now. Sliders stay the default for numbers, with − and + for fine control; numbers that are names (a port, a camera's index) are typed. All settings starts with every group open, for now. The pupil's size range is two radii (`min_radius`, `max_radius`; was a minimum area and a maximum radius). |
| 2026-11-15 | **Four tabs while tracking, in the order a session goes** (the PI): **Cameras · Eyes · Calibrate · Monitor**, instead of Adjust (with Eyes and Cameras inside) · Monitor · Calibrate. Starting tracking opens Cameras. *Show all settings* moves to a small switch at the bottom of Eyes. |
| 2026-11-15 | **The start screen's profiles, simplified** (the PI): the loaded one and the most started on top, one click each, with their counts; the rest under All profiles, grouped by the plugin that brings them; New profile beside it. The profiles that use a plugin moved into it (PLUGINS-SPEC 22.4). Then, the PI: the basic and realistic synthetic eyes named so, *Demo video* with torsion, MediaPipe and SaccadeJS one *Webcam* plugin, DPI's rigs renamed, and three profiles for Teledyne (FLIR) cameras. |
| 2026-11-15 | **The start screen's profiles: one dropdown** (the PI: radio rows above a dropdown were "confusing"): closed, the profile in use; open, the ones used most with their counts, then *All profiles* (bold) opening in place, grouped by plugin. **New** and **Edit** beside it, in place of the Settings button at the bottom (2026-11-16). |
| 2026-11-16 | **Built-in profiles stay read-only, and closing Settings asks** (the PI): Edit opens Settings on any profile; closing it with changes made while it was open asks Save (for a built-in one, Save as new profile, "…, mine" to start with), Keep unsaved or Cancel, as quitting does. |
| 2026-11-16 | **Settings: Profile · Plugins · System** (the PI): the profile in use on top (the start screen's list, New, Save, Save as, Rename, Delete) and three views of it, **Settings** (was the Tracking tab), **Rig** and **Data pipeline**; Plugins and System are this computer's. The Profiles tab's list of every profile goes. |
| 2026-11-16 | **The OpenIris logo's look** (the PI): the accent is the logo's lime instead of blue, with dark text on it; warm dark grays; the logo in the top bar. Calibration's color in the Data pipeline becomes violet. |
| 2026-11-16 | **A key on each Monitor panel** (the PI: "I don't know what the gray one is"): the Left eye and Right eye toggles at the top named two of the gaze panels' three lines, nothing of the Head panel's (whose yaw was the left eye's blue) or an output's. Each panel now names its own lines, from the engine; hiding one hides that name on every panel; lines that aren't an eye's never take an eye's color. The key is small text with a stroke of each color, not buttons, and each panel's header is one line of text right over its plot, the panels closer (the PI: they took too much room). The camera thumbnails move to the left of the traces (the PI: "more natural"). |
| 2026-11-17 | **A profile with a step whose plugin isn't here opens** (the PI: it couldn't be selected at all, to edit it): Start is off with the reason, and the Data pipeline marks the step *Not available*, to replace or remove. Torsion's overlay is only its spoke, without the number; a pupil contour's unseen angles are small faint dots (the PI: too salient). |
| 2026-11-17 | **The pupil in the logo's colors** (the PI): its edge lime, its center cross red (the pupil step's and DPI's hull's marks), and torsion's spoke red; the iris marks keep their green. |
| 2026-11-17 | **The Monitor follows a file playing** (the PI: it "does not behave as you want when you are scrolling and pausing"): it plotted by when samples arrived, so a pause scrolled the paused frame's numbers across and pushed the rest out, and a seek joined parts of the file as if one. Now the file's time is the axis, and a frame processed again replaces its row. |
| 2026-11-17 | **The Cameras view has no step marks** (the PI): the whole frames as the cameras give them, with the eye regions (and a face camera's eye squares) to place the eyes; the marks are on the Eyes view and the Monitor's thumbnails. |
| 2026-11-17 | **Playing several cameras' files, they seek together** (the PI: "the images of the two eyes are out of sync" when scrolling, in every view): a seek is applied by every camera at the same frame. The Monitor keeps 40 s of the file either side of the frame shown; its thumbnails say which eye. |
| 2026-11-17 | **The head under the Monitor's eye images** (the PI; first a slice in the Eyes tab, then "better in the monitor"): when a step gives the head's pose, the head in 3D and its pitch and roll in a bullseye, small. The angles are the pose's own (the PI's choice): a gravity output (`oi/head/gravity`, from a headset, a phone or an IMU) was the other way, not built. The Monitor, scrolling: frames more than two apart are never joined (a lone one a dot), where a spacing rule joined sparse frames. |
| 2026-11-17 | **A panel's y axis: Range and Zero** (the PI): small toggles by its arrows; a fixed range follows the data's median unless Zero is fixed too, with − and + to zoom; saved with the profile. |
| 2026-11-17 | **The subject's iris width in Calibrate** ([PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), the PI: "I thought we had agreed to have it there to edit it by hand"): the first row of *Models in effect*, and a row under each eye's numbers in *Calibrate by hand*, locked while a model made with it is in effect; *Clear the calibration* beside *Save* and *Load*. The Eyes tab's *Iris diameter* (`iris.manual`) went. |
| 2026-11-17 | **The largest pupil is the iris** (the PI: "lets not make the max pupil size editable. It should just be iris size"): *Pupil size*, a range, is *Smallest pupil radius* alone; the pupil step looks as far as the iris's radius, the subject's iris width (set in Calibrate) over the pixel size ([PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)). The *Add a tracking step* button reads *Add a step*. |
| 2026-11-21 | **No *Save the calibration…*** ([12](#12-calibrate), [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)): a run's file, its models and its frames, is the one kind of calibration file (the PI); *Load a calibration…* loads runs, a recording's from its `calibrations/`. |
| 2026-11-24 | ***Save the calibration…* is back, as the record** ([12](#12-calibrate), [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record); the PI: *"if we lock then really the store becomes the calibration record. Save, load, attach to recording"*): the models in effect and the runs behind them are one record, kept in memory and written when asked (a path, or the system's dialog), the one thing *Load a calibration…* reads; the list of the newest run files went with the run files. |
| 2026-11-24 | **The eye model's priors apart** ([13.2](#132-the-settings-view); the PI: *"let's separate those a bit"*, *"they are weird numbers, I don't understand"*): the six `prior.*` settings were rows named *Depth*, *Size*, *Kappa*, *Iris* among the run's settings, read as the eye's own values; they're widths, how far the fit may move each from where it starts (the rig's distances, a typical eye: 10.4 mm, 5° nasal; 0 holds it). A step's settings two or more in a folder of their own are a block under the step's, titled after the folder, saying what they are (`ComponentDeclaration::setting_folders`, the catalog's `setting_folders`, in the Settings view and the step's card); their help says "how far the fit may move…, ±". *(Superseded the same day: the six `prior.*` settings are gone, the population and the rig's head tolerance give the priors, PLUGINS-SPEC 8.5.3; the folder block stays for any step that declares a folder.)* |
| 2026-11-24 | **Settings · Eye model** ([13](#13-settings), PLUGINS-SPEC 8.5.4; the PI: *"add a new tab to settings that is eye model … select the animal model (or ethnic model, or age model) … everything editable should not show the ratios it should show in mms or deg … transparently save it as ratios, changing the globe size would change all other parameters"*, *"part of the profile … pull from an eye model database file shipped with openiris"*): a view of Settings · Profile beside Rig. The kind of eye, from the database (`populations/eye-models.json`); then its numbers in millimeters, degrees and the reach ratio: the eyeball's radius (the one size, which moves every part with it), the pupil's distance, the cornea's center and radius, the iris, the eyes' distance, the pupil's range, kappa and the reach up and down; and, folded, how far a calibration may move each (±). A change makes "<kind> (edited)", kept whole in the profile (`subject.population_edited`), with *Reset to <kind>*. Not built: *Save as…* a new kind in the user's folder, the lists by species (the selector is flat). |
| 2026-11-24 | **Eye model: what depends on what** (the PI: *"it is confusing, I can't totally follow what things depend on each other … the cornea radius changing does not seem to always make sense in the drawing"*, *"the center of the cornea labeled"*, *"the drawing should include the lens now"*, *"make the visual axis go all the way back to the retina"*): the drawing used to zoom to fit, so dragging the cornea's radius rescaled everything; its **scale now holds** (it follows the radius of the kind the numbers started from). It names its parts (B, A, C1 the cornea's center, the apex, the limbus, the pupil, the lens, C4 the center of the lens's back surface, the fovea) and draws the lens's two surfaces, the sclera's sphere about B through the limbus as the globe (it follows the cornea and the iris, which is why it moved with the cornea's radius while *Eyeball radius* did not), and the **visual axis** from the fovea, on that sphere, through the pupil, beside the **optical axis** (the pupil's axis), both labelled (the PI: *"label the optical axis … like the visual axis"*). **No circle for `R` as half the axial length** (the PI: that circle *"illustrates a confusion … the meaning of R"*), and then **`R` is the globe's radius, the sclera's** (*"R should be the radius of the globe"*): the solid sphere; it follows from the cornea and the iris, and typing it scales the whole eye. The typed numbers are the iris, the cornea's center and radius and the pupil's offset behind the limbus's plane (*"the pupil and the limbus … same plane"*); the limbus's plane, the pupil's distance and the apex follow, dim, below. **Hovering or dragging a number lights its part with its size** (a dimension line). The table has the lens (depth, thickness, the two radii, the two indices), a dim **Follows from the above** block (the apex, the limbus, the sclera's sphere, the axial length, C4 from C1), and says *all follow R* on the sizes. A number the entry would refuse (a lens radius under the largest pupil's) is **not taken, and says why**, instead of the eye falling back to the human one. Screenshots: `--settings 7`, `--eye-part N`, `--eye-scroll`. |
| 2026-11-24 | **The Settings view is gone; the Data pipeline is Profile's first view** (the PI: *"the (all) settings can disappear … nothing will be missing"*): every setting is in the pipeline's steps, the Rig, the Eye model or System. In the Data pipeline the **add buttons are above the diagram** and a card's **Remove** is at its top right (both were at the bottom); with **no box clicked the right panel shows every step's settings**, in the order the steps run, and a click on a box shows that step's card alone. (The Eyes tab's *Show all settings* stays.) |
| 2026-11-24 | **Eye model: the kind of eye, rendered** (the PI: *"render two eyes view from the front with a light also on the front maybe below the camera. Eye looking at infinity"*): under the drawing, a render of both eyes of the kind from the front (the subject's left on the right), looking at infinity, a light just below the camera, by the renderer from these numbers; drawn again in the background when a number changes. The picture is as wide as the column lets it but no taller than a third of the tab, the drawing above it taking the rest. The drawing's labels are kept inside it (a small eye's *C1* label ran off its left edge), and *visual axis* sits higher, clear of *apex*. PLUGINS-SPEC 8.5.4. |
| 2026-11-24 | **Eye model: R changes only when R is typed** (the PI: *"Just R should not change"*, *"Yes, C1 follows R"*): editing the cornea's radius, the iris's width or the cornea's center used to change the globe's radius, which followed from them. **The cornea's center is now derived** (it follows R, the cornea's radius and the iris's width, PLUGINS-SPEC 8.5.4): its row shows dim with its spread still typed; typing R scales the whole eye; the cornea's radius and the iris's width move the cornea's center and leave R. The intro and the rows' help say so. |
| 2026-11-25 | **A camera calibration is a change to the profile, like any other** (the PI: *"it should just follow the same rule as other changes to the profile. Ask at the end if it should be saved. Or have an option always to go to the profiles tab and hit save. It should note there that it has changes that have not been saved"*): applying the printed dot grid (and the iris) puts the lens and pose in the rig, which is the profile's; they are not kept on this computer. The Profile tab already says *N changes not saved*; the dot grid's last page now says it too, offers *Open Settings, Profile*, and *Done* asks the question quitting and closing Settings ask (*Save the profile* / *Save as new profile* for a built-in one, *Keep unsaved*, *Cancel*). The iris's *Apply* says in a toast that the profile has the change. The test that a fresh tracker found the calibration without a saved profile is now one that the calibration is kept by saving the profile (PLUGINS-SPEC 8.14 (d)). |
| 2026-11-25 | **The calibration's background luminance** (PLUGINS-SPEC 8.4): under *Start calibration*'s *Options*: *Background luminance*, *Vary the background* (off, sweep, steps; off by default), *darkest*, *brightest*, *one cycle* (8 s) and *steps in a cycle*. The target window's background is that level (mid-gray by default, as it was), changing while it varies, and the bullseye and the words take the contrasting color (black on a bright background). The result says when the background varied and an eye's pupil covered under 1 mm. |
| 2026-11-24 | **Rig and Eyes details** (the PI): *Edit* on the start screen opens Settings at **Rig**, not the Data pipeline (a missing step still goes to it); the Rig's 3D view zooms with **Ctrl (Cmd) and the wheel**, the wheel alone scrolls the page, and has **Reset, Front, Side, Top** buttons; the camera calibrations in the Rig start tracking themselves when it is stopped and open in Calibrate once a frame is in (the eye calibration still needs tracking started, to set the eyes up first). **Screen**, three cases: a local display has the display to choose, distance and width (0: as the display reports it) and under them its resolution, size and where the size comes from, with **Identify displays** (flashes each display's number, the targets' marked); a source that draws the targets itself (a headset) has no display and no resolution but still distance and **width**; a remote display is to come (a connected client serves as the display, an error and a reminder to connect one if none is; the API to list displays, their resolutions and flash their numbers). The display choice is also in Settings, System. |
| 2026-11-25 | **N marks the nose** on the eye images, the Cameras view and the Monitor's thumbnails (the PI: *"label the nose … that way it is not ambiguous things are mirrored or not"*): the point between the eyes projected through the camera as the rig has it (pose, lens, **mirror**), so it says what the *rig* believes. Inside the image it marks the place; outside, the edge it lies toward, with a small arrow. One of the Overlays choices (*Nose side (N)*), saved with the profile. When the N is on the wrong side of the picture, the rig's mirror flag or camera pose disagrees with the images. |
| 2026-11-25 | **Camera mounting: rotation, and what shows with the image** (the PI: *"rotation for upside-down or 90° cameras is similar to the mirror"*; *"camera views and all further processing should rotate the image according to the first one … roll is more of a small adjustment related to calibration"*): `rig.camera<N>.rotation` (0, 90, 180, 270) turns the frames before anything sees them, so the Cameras view, the Eyes, the steps and the recordings all have them as mounted; `roll` never turns the image. The Cameras view's camera rows are no longer a hand-typed list: each setting the engine declares `with_image` (a camera's exposure and gain from its source, its mirror and rotation from the rig) shows under its image, as a setting with a `preview` shows beside the eye in Eyes; the Rig card keeps all the rig's numbers. The N goes to the top or bottom edge when the nose lies above or below the image (a camera on its side). A rotated camera's ROI can't be moved there (it is in the sensor's own axes). |
| 2026-11-25 | **Steps and a camera's rotation change while tracking** (the PI: *"I wonder if this could be implemented and maybe also other changes to the data pipeline that now cannot be done"*): adding, removing, replacing or connecting a step, and a camera's rotation, apply while tracking by making the live side's data again (SPEC 7.3); not while recording or calibrating. A rotation or mirror a person changes forgets the models (*"it would never ever happen that you would change the rotation or the mirroring and expect to carry over a calibration"*) and turns the eyes' regions with the image. |
| 2026-11-19 | **N targets on a file's fixations** ([12](#12-calibrate), [PLUGINS-SPEC 8.8.3](PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations)): on a file, *Calibrate, N targets* runs on the subject's fixations (*Run on fixations*), not a procedure of its own (the PI's choice). In place of the gaze field: the stretch and how fixations are found, the gaze over time with the clusters, the clusters where they were, and a table to keep or discard each and type in its target. |
| 2026-11-19 | **A calibration's every-frame step is in the top row** of the Data pipeline, after the eyes, in calibration's color; the calibration row keeps what fits the models and the models the core gives; analysis keeps the third (the PI: "the part of the calibration that calculates the calibrated gaze should move to the top row of the pipeline. It happens every frame"). Settings · Rig draws the rig's frame at the point between the eyes, each axis toward its positive side (the PI: "so we know what's what and what is positive"). |
| 2026-11-21 | **Pupil smoothing is a subject parameter; pupil softness is gone** (the PI: "I dont know what the pupil softness setting does at all"; "the smoothing should become a subject setting"): softness only moved where the pupil step's rays start, so it changed the pupil in about 1 % of frames (blinks), and its band around the threshold looked like the edge it didn't set. The edge is now halfway between the pupil's level and the iris's on each ray ([plugins](../plugins.md#pupilcentroid)), and the threshold only says what's pupil. The smoothing (`pipeline.pupil.blur`) is per eye, under each eye, its preview the threshold's tint on the image smoothed. |
| 2026-11-21 | **A Torsion panel from the 3D eye; the measured one is *Raw torsion*** ([6.1](#61-trace-panels), the PI: "The monitor is missing a torsion from the 3D gaze. The other maybe should be labeled raw torsion"): the panel kind *Torsion* plots each eye's torsion in the head, the third angle of the eye model's orientation (`oi/gaze/eye_orientation`: Listing's law and the torsion measured together, as the subject sees it); `oi/torsion/angle`, the iris turned in the image against the reference, is named *Raw torsion*. |
| 2026-11-21 | **The 3D eye model on the eye** ([8.2](#82-subject-parameters), the PI: "Can the eye model gaze step add an overlay of the model on top of the eye image? That would be nice."): the eye model's step declares an overlay like any step, from its output `oi/gaze/eye_model`: where it has the eye on each frame, through its camera, in blue. First the globe's outline, the iris and the center; the PI: "that overlay is too simple … something that does give some sense of 3d", "the cornea spheres, the iris plane, and the globe sphere … not too crowded", "thinner lines without outlines and maybe more lines", "just the part of the cornea that is outside of the sphere of the globe", "all the cornea lines will be continuation of the globe lines", "we do need to display the iris ring, the intersection of the two spheres does not need a ring". So, in fine lines with no shadow: the globe's sphere faint, its outline and a grid fixed in the eye every 15° from the limbus back (bending as the eye turns, turned by its torsion); the cornea's cap, the same grid every 30°, so each of its lines goes on from one of the globe's, in dots (seen live beside lines: "dots for cornea for sure"); the iris's edge on its own plane, as the cornea shows it, only where the limbus doesn't hide it; the center of rotation, a cross without a label (a label sat on the pupil's outline). The interface draws the marks, a new one among them: a **sphere**, its grid drawn from its pose and the camera's lens. Checked in the app on the *Demo video* profile: the videos' eye models put the drawn iris on each iris, the grids tilt with the eyes' torsion. |
| 2026-11-21 | **Calibrate by hand draws the eye as the overlay does; the eyes beside the gaze** ([12](#12-calibrate), the PI: "in the calibrate by hand, let's just use the same display with maybe the addition of the corners for the eyelids. Looking at it I am not sure what the big circle is, is the actual globe or the eyelid sphere? It should be the globe!"; "the live view of the eyes that shows on the right should not show all the time, it should just be part of the live view that shows the targets and the eye position over it in 2d"): the placing view draws the model placed in 3D as Apply would place it (`calibration.preview`), with the component's own overlay marks, and the corners; the big circle was the globe drawn orthographically, sized by the pixel size at the pupil, about 18 % bigger than through the camera. The globe's outline is the edge to drag; the size typed is the pixel size at the pupil. In the Calibrate tab the eyes are in the Gaze card beside the field, not a column of their own. |
| 2026-11-21 | **The eye model drawn, not data; the iris ring whole; violet glints; marks on the image** ([8.2](#82-subject-parameters), [12](#12-calibrate)): the PI: "why is the overlay data at all? … it is never data", "a special new type of overlay that is a 3D model with pose … It is important enough", "then it does not need new data. We just need a new type of thing to draw": the eye model is a mark of its own, which the interface works out where it draws from the eye model in effect and the gaze given (PLUGINS-SPEC 10). "some portions of the iris ring, appear and disappear depending on the gaze direction, it's weird. why?": mostly a bug in finding where the cornea shows a point near the limbus (PLUGINS-SPEC 8.5.3); the ring is now whole, its hidden part in faint dots. "let's not draw the cross for the center, not useful": gone (Calibrate by hand keeps its + to drag). "in the eyes view let's not draw outside the frame of the image": the eye views clip the marks to the image; "in calibrate keep everything! we need to see the corners": Calibrate by hand doesn't. "that yellow does not pop enough": the glints and P1 violet. "the center of the pupil is always aligned with the tip of the cornea right? I wonder if it would look good to connect them": a line from the model's pupil to the cornea's apex, the pupil's axis, a point when the eye faces the camera. "the red torsion line can go. The cornea and sclera already shows the torsion quite well": torsion draws nothing on the eye. |
| 2026-11-21 | **Debug mode and the Debug tab** ([14](#14-debug); the PI: *"a debug image to see the undistorted iris over time"*, *"Those images should not take any cpu and only be active in debug mode, a main system setting. And they are only available locally I think."*): debug mode is a system setting, first in System; while it's on, a fifth tab, Debug, shows the steps' debug images by eye, each closed at first and made only while open; only on the computer that tracks. The first, torsion's iris: now in gray, as compared, and the reference. |
| 2026-11-22 | **From eye movements** ([12](#12-calibrate), [PLUGINS-SPEC 8.8.4](PLUGINS-SPEC.md#884-the-eye-model-fitted-from-eye-movements-by-the-iris); the PI: *"No! no target presentations for this … No interaction with the subject"*, *"make it work with frames coming as if it was live"*, *"show the globe similar to the manual, but then maybe have a plot of the objective function for each eye over steps"*): the procedure's view replaces the gaze field while it refines: each eye on the latest frame with the model so far, its numbers, its score round by round; *Use it now*, *Cancel*. |
| 2026-11-22 | **A procedure's switch; Set torsion reference gone** ([12](#12-calibrate), [PLUGINS-SPEC 8.1.1](PLUGINS-SPEC.md#811-calibration-runs), [8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)): the 3D eye model's procedures set the torsion reference; *Calibrate, 1 target* shows **Also set the torsion reference**, checked and greyed while none is in effect. The procedures' views (placing, fixations, refining) are the same, their answers from the run. |
| 2026-11-22 | **How wide the iris looks in Calibrate by hand; the typical iris unlocked** ([12](#12-calibrate), [PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand); the PI: *"what it is set by hand is in pixels, not mm"*, *"Leave an option in the set by hand to also adjust the iris size there"*): a circle about the pupil's center under each eye of Calibrate by hand, as wide as the calibration found the iris on the frame (its edge drawn as dots) or set by dragging it, its width typed in too. An *Iris size* procedure of its own, built first the same day, went. *Models in effect*'s *Iris width* is *Typical iris*, never locked; *Calibrate by hand*'s typed iris width (mm) went. |
| 2026-11-22 | **The globe's size typed as its width in the image** ([12](#12-calibrate); the PI: *"this pixel size at the pupil is a very weird way to give scale"*, *"what you actually change is the globe size, that's what should be editable"*): Calibrate by hand's *Pixel size at the pupil, mm* gave way to *Globe's width in the image, px*, the width drawn, what the outline drags; a width typed sizes it as dragging the outline there would (the pixel size in proportion), the drawn globe following partway, its depth also the rig's. The pixel size at the pupil is in its tooltip. |
| 2026-11-22 | **The eye's shape not set by hand** ([12](#12-calibrate); the PI: *"I think corneas center and pupil distance should not be possible to edit by hand. I don't think there is any way to do that"*; *"globe cernter and size, iris size and corners. Maybe an advanced toggle could let you see all the other parameters of the model in case someone did have the info and wanted to enter it by hand. but it will not be the normal use"*): Calibrate by hand shows the globe's center and width, the iris's width and the corners; the cornea's o that slid along the pupil's axis went; *Advanced* (off each time) shows the three a grid fits, the eye's size (the pupil's distance), the cornea's center and kappa, to type in; the cornea's radius, a fixed share of the eye's size that nothing fits, isn't one. The shape and kappa are otherwise the eye model in effect's, else the typical eye's. Asked first why the globe grew with the cornea's center: the globe is the sphere through the limbus, which the cornea's center carries (12.34 to 12.78 mm in radius for the cornea 5.7 to 6.2 mm). |
| 2026-11-22 | **The Cameras card; Calibrate by hand under Other ways** ([12](#12-calibrate), [PLUGINS-SPEC 8.14](PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d)): a card on top while a camera isn't calibrated (By the iris; Typed in and With a ChArUco board shown, not built), one line once they are; the procedures that need the cameras wait. Calibrate by hand moves under *Other ways*. |
| 2026-11-22 | **Start calibration and Drift correction; procedures as buttons** ([12](#12-calibrate); the PI: *"The calibrate 9 targets should just be Start calibration"*, *"The calibrate 1 target should be Drift correction or something like that"*, *"All other options should be folded"*, *"don't need the procedure headers"*, the targets' card *"within the calibrate n targets card maybe folded as options"*): every calibration's grid is *Start calibration* and its one target *Drift correction*; each procedure is its button; those with no targets under *Other ways*; *Targets are shown on* folded as *Options* in the procedure that shows several. The Cameras card's line says how the cameras are known plainly ("calibration approximated by the iris's size"). |
| 2026-11-22 | **Calibrate in the toolbar** ([7](#7-always-visible), [12](#12-calibrate); the PI: *"the normal calibration probably diserve its own button in between start/stop and record"*): between Start/Stop and Record, *Calibrate* runs the first calibration's procedure that shows several targets (*Start calibration*), greyed with why when it can't (not tracking, the cameras not calibrated); *Stop calibrating* while one runs. |
| 2026-11-22 | **Options, the screen from the rig, a replaced result, the result view; no Typical iris** ([12](#12-calibrate), [13](#13-settings)): Start calibration's *Options* hold the farthest target and the number of targets with the off-the-screen warning, and the screen as the rig has it (`rig.screen.*`, moved from `calibration.display.*`); a result whose models were replaced says so; the gaze field shows *Live* or *Calibration* (each target's frames as the fit puts them), in *Degrees* or *On the screen*; Models in effect lost *Typical iris* (no setting: a constant); Settings · Rig says how each camera is known, read-only, with *Forget its calibration*. |
| 2026-11-22 | **The gaze field, one view** ([12](#12-calibrate)): the targets, each eye's gaze now and every frame the last calibration collected as its fit puts them, in degrees; no *Live*/*Calibration* or *Degrees*/*On the screen*, no mean per target (the PI: *"I would like to see all the points that went into the calibration not just the mean"*); the points from `calibration.points`, not the status. |
| 2026-11-22 | **Targets counted, Typed in opens the rig** ([12](#12-calibrate)): *Targets* is how many in all, 3 in a row, 5 in a cross, 9 in a 3 × 3 grid or 13 (the 9 and one in the middle of each quadrant), the same layouts for every calibration (`calibration_targets`; the PI: *"the number of targets in calibration should be total, not just the grid"*); a regression offers 9 and 13, fewer can't fit its map. The Cameras card's *Typed in* opens Settings · Rig (the PI: *"typed in camera calibration should just open the rig configuration"*). |
| 2026-11-22 | **The targets' aspect ratio** ([12](#12-calibrate)): Start calibration's *Options* add *Aspect ratio* (1:1, 5:4, 4:3, 16:10, 16:9; 4:3 by default), beside *Farthest target, horizontally*: the top and bottom targets at that over the ratio (the PI: *"an aspect ratio option that maybe defaults at 4:3 so the vertical excursion is less than the horizontal. Which makes sense for most displays"*). |
| 2026-11-22 | **The Cameras card's With the printed dot grid** ([12](#12-calibrate), [PLUGINS-SPEC 8.14](PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d)): the third way, in place of *With a ChArUco board* (shown, not built), is the old OpenIris's camera calibration (the PI: *"it should have the instructions and the link to the pdf to be printed. Just use the same"*): its view beside the card in three steps, what's needed (the old manual's instructions, the printable page's link, the rulers for the printer's scale), the views of the page (the cameras live with the dots found, captures at positions typed) and the results (each camera's lens and pose with their error), *Apply*, then the rig drawn in 3D. Settings · Rig says "Calibrated with the printed dot grid". |
| 2026-11-23 | **Eyes that see the targets in Options** ([12](#12-calibrate), [PLUGINS-SPEC 20.4](PLUGINS-SPEC.md#204-which-eye-saw-the-target)): the Varjo work's `calibration.eyes`, drawn beside each *Run* there, is under *Start calibration*'s *Options* here, with the targets it shows (the merge: procedures are buttons, no *Run*); the progress bar says the eye that sees the target. |
| 2026-11-25 | **One target, one button, two names** ([12](#12-calibrate), [PLUGINS-SPEC 8.8](PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start); the PI: *"The same button should be used to either calibrate with one target when no model is available or for drift correcting when model is available"*): *Calibrate, 1 target* while the calibration has no model in effect, *Drift correction* once it has one, the core's choice in `calibration.list`; the drift is recorded after a placement by one target too, and the result says how far the head moved since the calibration (the head model keeps `at_calibration`). |
| 2026-11-25 | **The head model's lines in Models in effect** ([12](#12-calibrate), [PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references); the PI: *"what is the UI that we need? build it"*): when and how the head was calibrated, how far it has moved since the last correction, and each correction closed under *Corrections (N)* with the slip step's gap; checked in the app on the realistic rendered eyes (a grid, then two corrections after the head moved). |
| 2026-11-25 | **The rotation as buttons with arrows** ([5.2](#52-cameras-view); the PI: *"the rotation could be some other type of buttons side by side maybe with an arrow pointing in the up direction to be more obvious what the rotation is instead of a drop down"*): a choice whose values are clockwise turns in degrees (`ParamDesc::turns`, declared with `Settings::AsTurns`: a camera's rotation) draws as buttons side by side, each an up arrow turned by it and its degrees (↑ 0°, → 90°, ↓ 180°, ← 270°), the arrow being where the top of the camera's sensor ends up in the image shown; the one in effect in the accent color, and a note to their right when there is room ("arrow: the camera's up", the PI: *"add a note to the right (there is room) arrow points up"*). Wherever the setting is drawn, the Cameras tab and Settings · Rig. |
| 2026-11-25 | **The source is not changed in the Data pipeline; one population; lights live; a simulator's world in the Rig, folded** ([13](#13-settings-for-anyone); the PI: *"Change the source type in the data pipeline window does not make sense at all"*, *"maybe the synthetic eyes just go with the choice of eye model"*, *"lights can be added and changed live"*, *"for the rendered settings you can just keep them in the rig but grouped and folded"*, *"fix the alignment of things in the right panel"*): the Source card says which source it is and links to the Rig, with no dropdown and no *Source* add button; the renderer draws the subject's population (`subject.population`, one choice; `source.rendered.population` is gone, a rendered profile says `subject.population`); `rig.lights` and `rig.lights_fixed_to` change while tracking (a fit on the glints is forgotten when a person changes them); a simulator's settings other than its camera's own (`ParamDesc::simulation`, `section`) are in Settings · Rig under *Simulation*, folded and grouped (Setup, Subject's head, Subject's eye, Look, Image, Light, Custom cameras and lights); the source's rows sit in a card of their own, lined up with its text. |

## 11. Open questions

1. **[open]** **Camera arrangement in the Cameras view:** how a profile lays out several cameras (a grid, eye
   cameras first, a scene camera large?). As built: in camera order, up to three per row; no
   profile chooses.
2. **[open]** **Validation:** a procedure that only measures the error on new targets, without fitting; and
   whether a fit is accepted automatically (now) or after looking at it. As built: no validation
   procedure; a fit is in effect as soon as it's made, its quality the left-out error and the
   drift.
3. **[open]** Three more, found in the review of 2026-11-15: where the camera calibration tool
   opens (4, the Rig tab); whether Space starts and stops tracking (9); and the one dialog while
   tracking, *Record anyway?* (7). And 13.2's groups all open at first, "for now".

## 12. Calibrate

A tab of the main window while tracking, between Eyes and Monitor. Calibrations
([PLUGINS-SPEC 8](PLUGINS-SPEC.md#8-calibration)) are chosen in Settings · Tracking like any
other step; this tab runs them. (*As built,* they're added in Settings · Data pipeline, its
*Calibration* button, since *Tracking* became the settings list, 2026-11-14; their settings are
in Tracking.)

```
┌────────────────────────────────┐ ┌─ Gaze  ● left ● right ● both ──────────────┐
│ Cameras: calibration approxim… │ │    ○          ○          ◉      ┌──────┐   │
│                  [Recalibrate] │ │                                 │  ◐   │   │
├────────────────────────────────┤ │    ○          ○ ·~~●     ○      └──────┘   │
│ [▶ Start calibration]          │ │                                 ┌──────┐   │
│ Look at each target… 9 targets │ │    ○          ○          ○      │  ◐   │   │
│ Done 10:42: error 0.2°         │ │                                 └──────┘   │
│ ▸ Options (where targets show) │ │                                  (eyes)    │
│ [▶ Drift correction]           │ │                                            │
│ Look at the center target.     │ │                                            │
│ ▸ Other ways                   │ │                                            │
├─ Models in effect ─────────────┤ │                                            │
│ ● Eye model              ↺     │ │                                            │
│ [Save…] [Load…] [Clear the c…] │ │                                            │
└────────────────────────────────┘ └────────────────────────────────────────────┘
```

The eyes, small as Monitor's camera thumbnails with their marks, are part of the Gaze card, beside
the field (the PI, 2026-11-21: the live view of the eyes "should not show all the time, it should
just be part of the live view that shows the targets and the eye position over it in 2d"): what
replaces the field (placing by hand, typing a file's fixations' targets) has no column of eyes
beside it.

- **Cameras** ([PLUGINS-SPEC 8.14](PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
  (d), 2026-11-22): while a camera isn't calibrated, a card above everything, "The cameras aren't
  calibrated", with three procedures laid out as the others are: **By the iris**, **Typed in** and
  **With the printed dot grid**; *Typed in* opens Settings · Rig, where each camera's
  numbers are typed (a measured number typed makes the camera typed in); every procedure that needs the cameras
  says so and can't run. *By the iris* holds a frame: each camera's image with a circle about each
  pupil (the iris found proposes it; its edge dragged, its width typed, *Iris width in the image,
  px*), *Distance from the camera to the front of the eye, mm*, and *Apply*: the subject looks into
  the camera. *With the printed dot grid* (the old OpenIris's camera calibration, its page and
  manual unchanged) opens its view in the gaze field's place, the card's title, *Cameras, with the
  printed dot grid*, over its three steps (*1 What's needed › 2 Views of the page › 3 Results*,
  the one open in the accent color), each step's content scrolling above its buttons. *What's
  needed*: why the page isn't tilted; *1. The page*, how to print it, and **Open the printable page
  (PDF)** (the old OpenIris's website, in the browser); *2. The printer's scale*, *The horizontal
  ruler measures, mm* and *The vertical ruler measures, mm* (150 each to start), with what they
  say ("0.45 % larger across, as designed up and down"; amber past 2 %: "was it printed at 100 %
  (Actual size)?"); *3. Where it goes*, *The eye's center of rotation behind the page, mm* (10);
  *4. The steps*, the stage or spacers, and *From the camera to the page, if one position only,
  mm* (the rig's to start); *Fit the lens's radial distortion (k1)*, on; **More in the user
  manual**; **Next: the views**, *Cancel*. *Views of the page*: each camera live, a few times a
  second, side by side, its dots circled (green when it can use them, amber when not) and the
  grid's center a red cross, a line under each ("The left eye's camera: grid A, the left eye's;
  412 dots, 21.3 px apart: ready", or why not); *Page position, forward, mm*, *Frames to average*
  (20), **Capture** (the frames averaged, the view kept; greyed with why while no camera sees a
  grid it can use or tracking is off); a table of the views (position, each camera's dots or why
  it wasn't used, *Remove*); **Calculate**, *Back*, *Cancel*. *Results*: per camera its grid and
  views, then *Error of the fit* (px, µm at the page, each view's), *Pixels per mm at the page*,
  *Focal length*, *From the eye's center*, *Seen from the eye*, *Head's up in the image* and *Radial
  distortion k1*, each with ± its standard error ("assumed" when every view was at one position),
  a note on what ± is and what isn't measured; **Apply** (greyed while a camera can't be
  calibrated), *Back to the views*, *Cancel*. Applied, it says so, and the rig is drawn in 3D as
  Settings · Rig draws it, with *Open Settings, Rig* and **Done**. Once every camera is known, the
  card is one line, how they're known ("Cameras: by the iris", "calibrated with the printed dot
  grid") and **Recalibrate**, which opens it again. The PI: *"Maybe it should appear as a card on
  top when there is no calibration available with the 3 options. But 90% of the users would never
  have to do this so it should not crowd the more normal ui for calibrating. Its similar to the
  calibrate by hand issue."*
- **Procedures:** every procedure of the calibrations in use, each with what it makes and
  what it needs; the ones few people need (Calibrate by hand) under **Other ways**, closed. One whose inputs nothing tracks says so ("Needs Head orientation, which nothing in
  this profile tracks. Add Face (MediaPipe) first.") and can't run. **Run** starts it; a progress
  bar shows the target and the phase (settling, collecting), with **Stop**; the result (error,
  or why it wasn't fitted) stays below it. A procedure with a switch shows it as a checkbox above
  **Run** ([PLUGINS-SPEC 8.1.1](PLUGINS-SPEC.md#811-calibration-runs), 2026-11-22): the 3D eye
  model's *Drift correction* has **Also set the torsion reference**
  (`calibration.gaze.eye_model.torsion_with_one_target`), checked and greyed while no torsion
  reference is in effect (its tooltip: "On: no Torsion reference is in effect, so this procedure sets
  one."), off by default once one is (the PI: *"Checked by default when there is no torsion
  reference. Unchecked when there is one already"*). *Set torsion reference* is gone: every procedure
  of the 3D eye model sets it ([PLUGINS-SPEC 8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)).
- **Models in effect:** each model, where it came from, when, by which procedure, and how good. (*Typical
  iris*, the width assumed, went 2026-11-22: a constant of the typical eye, no setting,
  [PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand).) Then, as before,
  each model, where it came from, when, by which procedure, and how good
  (the error on left-out targets, the drift one target found after a grid, or "an average eye,
  placed by one target"); the reset arrow forgets it (its calibrated data stops). Loading a profile
  starts uncalibrated, unless the profile names a calibration. **As built (2026-11-24):** the models
  in effect and the runs behind them, with their frames, are one calibration record, kept in memory
  (the result says so); *Save the calibration…* writes it (a path, or the system's dialog) and
  *Load a calibration…* puts one back, from a path or the system's dialog (a recording keeps its own,
  `<name>_calibration.json`). One made with other steps opens
  *Other steps*: what differs, with *Use its steps* (only while stopped), *Load anyway* and
  *Cancel* (`calibration.save`, `calibration.check`, `calibration.load`;
  [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)). **Clear the
  calibration** (beside them, built 2026-11-17, PLUGINS-SPEC 8.13) forgets every model in effect at
  once, as each one's reset arrow does for one (`models.reset {}`) and the runs behind them go;
  *Load a calibration…* can put it back, its eye model's iris with it.
- **One target and the grid:** every gaze calibration has *Start calibration* (the grid) and
  *Drift correction* (one target) ([PLUGINS-SPEC 8.8](PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)).
  **One target is one button with two names** (2026-11-25): with no model in effect for that calibration it is
  *Calibrate, 1 target* (a typical eye, or a regression's average map, is placed on the look at the center),
  and with one in effect (a grid's, a placement's, an earlier one target's) it is *Drift correction*. The core
  names it (`calibration.list`'s `name` and `description`; the procedure's id stays `one_point`), so every
  interface shows the same; its result says how far gaze was off and, for the 3D eye model, how far the head
  moved since the calibration (left, up and roll, from the head the calibration found, never from the
  correction before).
  Each procedure is its button, named so (no header line, no *Procedures* heading; the calibration
  it belongs to beside it when there are several), its description under it, *Start calibration*
  first; the ones with no targets shown (Calibrate by
  hand, From eye movements, Calibrate on the reference tracker) under **Other ways**, closed. Where
  the targets are shown (the screen, its distance and width) is under **Options**, closed, in the
  procedure that shows several (the PI: *"The targets part of the options should be within the
  calibrate n targets card maybe folded as options"*, *"it does not make sense to be a seprate
  thing"*). *Options* (2026-11-22, the PI: *"some more options. For example, the max eccentricity of
  the targets. Which then is what should have the warning if they fall outside"*): **Farthest target**
  (the procedure's `amplitude_setting`, horizontally), **Aspect ratio** (its `aspect_setting`: the
  top and bottom targets at the farthest over it, 4:3 by default) and **Targets** (its `count_setting`:
  3 in a row, 5 in a cross, 9 in a 3 × 3 grid, 13 with the quadrants' middles), **Eyes that see the
  targets** (`calibration.eyes`, the core's, for every procedure that shows targets: Binocular;
  Monocular, both eyes; Monocular, left or right eye only; [PLUGINS-SPEC 20.4](PLUGINS-SPEC.md#204-which-eye-saw-the-target)), the off-the-screen
  warning and *Fit to the screen* beside them (the procedure's own line says only "Some targets are
  off the screen: see Options"), and the screen as the rig has it, with *The screen, in Settings ·
  Rig*.
- **The head model says how far the head has moved** (2026-11-25, [PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references)):
  under the head model in *Models in effect*, when and by which procedure the head was calibrated
  ("Calibrated 14:31:30 · gaze.eye_model: Start calibration"), then "The head is where it was calibrated" or, after a
  correction, "Corrected 14:32:21: the head moved 1.5 mm left, 0.3 mm down, 0.4 mm forward, roll +0.5° since the
  calibration" (always from the calibration's head, never from the correction before), and **Corrections (N)**, closed:
  each one's time, its move since the calibration and how closely the slip step had predicted it. The lines come
  from the head model's `at_calibration` and `corrections`.
- **A result says when its models were replaced:** the last result's line stays only as long as the
  models it made are in effect; once something replaces them (a profile's calibration, a file
  loaded, a clear, another run) it's dimmed and says so: "No longer in effect: replaced by
  JorgeOneTarget.json" (`calibration.status`'s `result.replaced`). (The PI, shown "Done 19:29:55" over
  the models a profile had loaded since: *"the information in green and whats below with the models
  seems contradictory"*.)
- **The gaze field shows the targets and where the eyes are, one view:** each eye's gaze now (a
  dot with a short trail) and, after a calibration with targets, every frame it collected, at its
  target, where its fit puts each eye's gaze (small dots in the eye's color; none averaged), with
  each eye's median distance from their targets ("Calibrated 19:29:55, as its fit puts them: 412
  frames at 9 targets; from their targets, at the median, left 0.31°, right 0.27°"). In degrees
  (Fick angles from between the eyes, as the targets are), the screen outlined dashed. Hidden while
  a procedure runs and once the result's models are replaced. The points come from
  `calibration.points`, fetched once a result (the status is fetched every poll). The PI: *"I would
  like to see all the points that went into the calibration not just the mean ... just one to show
  target positions vs eye positions"* (no *Live*/*Calibration* or *Degrees*/*On the screen*). A
  procedure that needs another first (the webcam network's one target needs a grid) greys *Run*
  and says why.
- **By hand** ([PLUGINS-SPEC 8.8.1](PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand), built
  2026-11-15): *Calibrate by hand*, the third procedure of the *3D eye model* (`gaze.eye_model`,
  beside *Drift correction* and *Start calibration*; a component of its own until 2026-11-16), an
  alternative to the 9 targets, has no target. Its *Run* holds the frame
  shown (its row says "Placing by hand on frame N") and shows each eye's image large in place of the
  gaze field, the eye model drawn on it as the live overlay draws it (the PI, 2026-11-21: "just use
  the same display with maybe the addition of the corners for the eyelids"; the engine's
  `calibration.preview`, drawn with the component's own marks): the globe's outline and grid, the
  cornea's cap in dots, the iris's edge (the limbus), its center a +; with an o at the cornea's center
  to slide it along the pupil's axis, the pupil, the glints; and a circle about the pupil's center,
  how wide the iris looks (built 2026-11-22, the PI: *"Leave an option in the set by hand to also
  adjust the iris size there"*, *"based only pupil center ... No distortion"*, *"keep it fixed"*): as
  wide as found on the frame, the iris's edge found drawn as dots, or as the eye model in effect has
  it; not known, faint, as wide as the iris the eye model draws. Its edge drags it (white while held);
  it stays on the pupil, so with the eye looking away it sits off the iris, a frame where the eye faces
  the camera best. Dragging the + (or anywhere) moves the
  globe, its outline sizes it (white while held; the drawn globe follows only partway, its depth also
  the rig's); the wheel zooms, the arrow keys move it a pixel (with Shift, a fifth). Under each image its
  numbers, typed in too (the globe's center, *Globe's width in the image, px* (what its outline drags; typed, it's sized as that drag would, the pixel size at the pupil in its tooltip), *Iris width
  in the image, px*, the corners; with *Advanced* on, under the eyes, the model's other numbers, not the
  normal use: the eye's size (the pupil's distance), the cornea's center, kappa (the eye model in effect's,
  else the typical eye's; no frame shows them by eye)), the iris's width
  with where it came from ("found on this frame", "the eye model in effect", "a step", "set here") and
  its true width through the globe placed (the globe's size sets it, PLUGINS-SPEC 8.13), where the
  eye looks on that frame with the rig's camera, where placing started, and *Start again*. The eye's
  corners, for the lids on the eye model ([PLUGINS-SPEC 24.10](PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)),
  are two squares labelled *inner* and *outer* to drag to where the lids meet, starting where the
  eye model in effect has them, else where the typical eye's are, and moving with the globe, typed in too;
  when they're beyond the image the view opens zoomed out to show them, the image dark around it,
  and the wheel zooms out to half the image's size. Under
  them: *The subject looks at the zero position on this frame*, *Follow the video* (the same model
  on the frames coming in, turned by each frame's pupil), and *Apply*, *Another frame*, *Cancel*.
  Live and on a file alike; no target window opens.
- **From eye movements** ([PLUGINS-SPEC 8.8.4](PLUGINS-SPEC.md#884-the-eye-model-fitted-from-eye-movements-by-the-iris),
  built 2026-11-22): the 3D eye model's fourth procedure, for videos with no calibration in them: no
  targets, nothing asked of the subject, the frames as they come, live or a file playing. Its *Run*
  starts it (its row says "Refining as the frames come", and the phase) and, in place of the gaze
  field, shows each eye on the latest frame kept with the eye model so far drawn as the live overlay
  draws it (`calibration.refining`, the component's own marks; the PI: *"It would be nice to show the
  globe similar to the manual, but then maybe have a plot of the objective function for each eye over
  steps"*), under it the globe's center and pixel size, the frames kept, how far the eye turned and,
  once it has checked, how well the globe is known, and the score round by round (a plot); above, how
  it stands (how far the eyes have turned against what they need, how far the globes moved lately) and
  a bar. *Use it now* ends it with what it has, *Cancel* fits nothing. Its model's line in *Models in
  effect* says "placed by the iris", with how well each globe is known.
- **On a file** (videos or a recording in place of the cameras): no target is shown, and the tab
  says how each procedure runs: one target takes the next frame; more run on the subject's fixations
  (below), their **Run** reading *Run on fixations*. One target over a stretch of the file (SPEC
  16.9) runs through the commands; its row and the playback bar show how far, and a notice the
  result. A recording's models
  are in effect as recorded, changing at the frames they changed (SPEC 16.2). **Draft
  ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar)):** *N targets* on
  a file that gives its targets, while it plays. **Built:** *Drift correction* runs any time on a
  file, playing or paused, and takes the next frame as the subject looking at the center; no target
  window opens over a file.
  **Built (2026-11-11):** *Calibrate on the reference tracker* runs on a file that gives another
  tracker's gaze ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)): its progress is "Through
  the file", the playback bar says "Calibrating on the reference tracker: 208 of 613 frames", and a
  notice gives the result when it ends, with "Reprocess to apply it to every frame".
- **On the subject's fixations** ([PLUGINS-SPEC 8.8.3](PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations),
  built 2026-11-19): *Start calibration* on a file. *Run on fixations* runs a stretch of the file
  from the frame shown (pause where the calibration starts), a minute at most, as fast as possible:
  the playback bar says "Finding the subject's fixations: frame N of A to B". Then the file plays
  again, paused where the stretch starts, Calibrate opens, and the procedure's row says "11
  clusters: type in their targets". In place of the gaze field, *Start calibration, on the
  subject's fixations*: what was found (the frames, how many fixations and clusters, and what they
  were found in: the calibration's gaze, or the pupil through an average eye); **Frames** *from* *to*
  with **Find again** (in what was run through) or **Run again on these frames** (beyond it), and
  *A fixation within* and *one target within*, in degrees; the gaze over time, horizontal and
  vertical, each cluster's fixations shaded in its color with its number; the clusters where the
  rough gaze was, each a numbered disk (larger, held longer) with the target typed in under it, the
  frames faint around them; and a table, a row per cluster: **Keep** (a glance shorter than 0.3 s
  starts unticked), its number, where the gaze was, how long it was held, and **Target h°**, **v°**
  typed in, starting from the grid's. Pointing at a cluster anywhere lights it everywhere. Under them:
  **Fit** (greyed while a kept cluster has no target, which it names), **Suggest from the grid** at
  the grid's amplitude (its setting, editable there), and **Cancel**; a fit that's refused says why
  and keeps everything. When the clusters spread far more or less than the grid, it says so.
- **Targets that don't fit:** the tab says how far the target screen reaches at the viewing
  distance (a laptop at 60 cm: about ±14° × ±9°). A procedure whose targets go beyond it says so,
  and the gaze grid offers **Fit to the screen**; the gaze field outlines the screen. Targets are
  Fick angles ([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-presenters)), so the screen
  reaches less far up and down toward its sides: the reach given is across its middle, a target is
  off the screen when its own point is, *Fit to the screen* offers the largest grid whose every
  target shows, and the outline's top and bottom curve in toward the corners. A target
  that's still off the screen is never a silently empty screen: the target window says where it
  would be. While a procedure runs, keys other than Esc do nothing (Space no longer stops
  tracking under the subject).
- **Targets are shown on** (under the calibration's *Options*): the screen (0: a second screen if there is one), the viewing
  distance and the screen width (0: as the screen reports it), to place targets in degrees. A
  stimulus program can show them itself, from `calibration.status` and the events. The screens
  offered are those of every presenter connected: the tracking computer's (the app running
  there), an interface's on another computer (the app shows them in its own window), or a separate
  program's ([ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)). *Not
  built:* presenters; the screens offered are the app's own computer's, and an app connected to
  an engine elsewhere draws the targets on its own screen.
  **Show the gaze on the calibration screen** (under the Gaze legend, off at start): a dot where
  each eye looks on that screen in the legend's colors (left blue, right orange, both white: a
  webcam network gives one gaze for both eyes), in a window of its own over everything there,
  transparent and letting clicks through. It uses the calibration's screen point, or each eye's
  line of sight from where the rig says the eye is, to the screen at the viewing distance
  (PLUGINS-SPEC 8.12); it's hidden while a procedure
  shows its targets (the subject shouldn't see it), and empty until a gaze calibration is fitted.
- **Gaze:** the targets of the gaze procedure as rings (the one shown filled), and each eye's
  calibrated gaze with a short trail; "Not calibrated" until a model exists. Each eye's dot is where
  its line of sight meets the screen, seen from between the eyes as the targets are, so both sit on
  a target the eyes look at; the numbers beside the legend are each eye's own angles, about 3°
  inward at 60 cm (PLUGINS-SPEC 8.12).
- **The eyes:** each camera's image, small, with what was found on it, as in Monitor: to see the
  pupil is still found while the subject looks at the targets. In two or three columns when one
  doesn't fit (three cameras per eye). Clicking one opens Eyes.
- **The target window:** full screen, mid-gray, a white disk that shrinks while the eye gets there
  and holds while samples are collected, with a black center; Esc stops.
- **Monitor** can show calibrated gaze (Gaze horizontal, Gaze vertical panels). Showing only
  calibrated data once calibrated (Decisions) is not done yet ([6.1](#61-trace-panels)).

## 13. Settings for anyone

**Status:** built 2026-11-14, from the PI's review of the Settings window, with the PI's answers of
the same day ([13.7](#137-answers)): sliders stay the default for numbers, with − and +; numbers
that are names are typed; the pupil's size range is two radii; the tabs are Profiles · Plugins ·
System · Tracking · Rig · Data pipeline, and Settings opens at Profiles (the tab first called All
settings is *Tracking*); a camera's rig numbers are in its block; the Settings view starts with
everything open, for now; the Add card has
Sources and Sinks now. Settled as written unless the PI says otherwise: the webcam's size. Where
the build differs from the draft, the text says so (*as built*).

**Why (the PI):** the settings are all numbers, nearly all sliders, and things that are one (a
rectangle) are split into rows; adding to the Data pipeline means scrolling through long
descriptions, with sources and sinks mixed in with steps; and a setting can only be found by
knowing which step's card holds it. Rig and Data pipeline are graphical tools, mostly for experts,
and overwhelming to some users: the window needs a tab that anyone can use.

### 13.1 The tabs

**Profile · Plugins · System** (the PI, 2026-11-16: "a tab for profile settings and then inside
the options to see the rig or to see the data pipeline… instead of the tracking tab"). What
belongs to the profile in use is in one tab; what belongs to this computer, whatever the profile,
in the other two.

- **Profile:** on top, the same list as the start screen ([4](#4-setup)), to change the profile
  (idle only), with **New**, **Save** (yours only: a built-in profile stays as it is), **Save
  as…**, and for yours **Rename…** and **Delete…**; under it its description, and how many
  changes aren't saved in it. Then three **views** of it: **Settings** (for anyone, 13.2), **Rig**
  and **Data pipeline** (the graphical tools, mostly for experts: how things fit together, where
  steps are added and removed and the rig is drawn). Every setting is in the Settings view, so
  nobody needs the graphical ones to change a value.
- **Plugins** and **System:** this computer's. System starts with **Debug** (debug mode,
  [14](#14-debug)).

(Before 2026-11-16: Profiles · Plugins · System · Tracking · Rig · Data pipeline, with every
profile listed in Profiles with its description; the list on top replaces it.)

**Settings opens at Profile, on its Data pipeline** (the PI) from the ☰ menu, every time: it no
longer reopens at the tab last used ([7](#7-always-visible), decision of 2026-11-08). What opens
Settings for a reason still opens its view: *Show in Data pipeline*, the Rig box, the Recording box
(System), Edit on the start screen (the Settings view), New (the Data pipeline).

### 13.2 The Settings view

Called *All settings* while it was built, then the *Tracking* tab (the PI, 2026-11-14), then the
Profile tab's **Settings** view (2026-11-16): every setting of the profile in use.

Every setting of what's in use (the rule of [4](#4-setup): the source in use, its cameras, the
steps in use), one row each, organized by what a person wants to change rather than by how the
pipeline is built. Each setting appears in one place only.

```
[ Search settings…                                ]   12 match    ○ Changed only

THIS SUBJECT                  Right eye                  Left eye
  Pupil threshold             − ━━━●━━━━ +  58           − ━━━●━━━━ +  60        ↺
  Pupil smoothing             − ●━━━━━━━ +  0 px         − ●━━━━━━━ +  0 px
  Smallest pupil radius       − ━●━━━━━━ +  4 px         − ━●━━━━━━ +  4 px
  Glint threshold             − ━━━━●━━━ +               − ━━━━●━━━ +
  [Copy right to left]

RIG
  Synthetic eyes (simple)           frame rate, noise, pupil…
  Camera 0 · sees the right eye · sensor 640 × 480
    Sees           [ Right eye ▾ ]
    Eye region     Automatic: all of it                      [ Set ]
    ROI            x 120   y 80     400 × 300 px             [ Full ]
    Exposure       − ━━━━●━━━ +  4.0 ms
    Gain           − ━●━━━━━━ +  2 dB
    Place and lens
      Fixed to     [ Head ▾ ]
      Place        azimuth 20°   elevation −10°   60 mm   roll 0°
      …
  Camera 1 · sees the left eye · sensor 640 × 480  …
  Eyes and lights
    Lights         forward  left    up
                1  40 mm    14 mm   -24 mm   ×
                [+ Add]
  Screen  …

CALIBRATION
  ▾ 3D eye model          ‹its short line›
      …

TRACKING STEPS
  ▾ Pupil (centroid)      ‹its short line›                   Show in Data pipeline
      Blur          − ━●━━━━━━ +  0 px
      …
  ▾ Glints (bright spots) ‹its short line›
      …

ANALYSIS STEPS
  ▾ Saccades (velocity)   ‹its short line›
      …
```

**The groups,** each from what the engine already knows (the app names no plugin):

- **This subject:** the subject parameters the steps in use declare (`profile.status` `adjust`,
  [5.3](#53-subject-parameters)), as the Eyes tab shows them: the eyes
  side by side as if looking at the subject (the right eye on the left, [5.1](#51-eyes-view)), each
  in its color, with *Copy to the other eye* (*as built:* *Copy right eye to left* and *Copy left
  eye to right*). A face step's settings, which aren't per eye, span both, as in 5.1 (*as built,*
  none now: every setting with a preview is per eye, 8.2).
- **Rig** (2026-11-14, the PI: one group called Rig, as Settings, Rig has it): the source's own
  settings first, under its name; then a block per camera, titled
  with what it sees and its sensor: what it sees (`rig.camera<N>.sees`), the region of each eye it
  sees (`eyes.<eye>.*`), and the source's settings for that camera (`source.<name>.camera<N>.*`,
  the naming every camera source uses, [5.2](#52-cameras-view)). Last in the block, **Place and
  lens:** the camera's rig numbers (`rig.camera<N>.*`: what it's fixed to, the mirror, its place,
  the lens), as in its card in Rig (the PI). Then **Lights** (the lights and what they're fixed
  to, `rig.lights` (each with its yaw, pitch and beam), `rig.lights_fixed_to`; where the eyes are is the head model's, PLUGINS-SPEC 8.14) and the **Screen** the calibration targets are shown on
  (`rig.screen.*`).
- **Calibration:** each calibration step in use, with its short line
  ([13.4](#134-adding-to-the-data-pipeline)). A step's settings in a folder of their own, two or
  more, are a block under the step's, indented like *Place
  and lens*, titled after the folder (*Prior*) with the phrase the step gives it
  (`setting_folder(folder, note)`, the catalog's `setting_folders`): how far the fit may move each from
  where it starts, so the numbers aren't taken for the eye's own. The same in the step's card in Data
  pipeline. Any step's, by the one rule; a lone setting in a folder stays among the step's.
- **Tracking steps** and **Analysis steps,** apart (the PI): the steps on the whole frame and on the
  eyes, then those after each sample, each in the order they run: its name as in its box, its short
  line, and **Show in Data pipeline** (that tab, with the box selected); then its settings, the same
  rows as in its card, without those in This subject.
- **Other** (*as built*), at the very end, only when there is something: any setting of what's in
  use that none of the groups above holds, by its section, so a search always finds it.
- **Not the System tab's** (recording, engine, profiles folder, remote control, interface): it has
  its own tab (the PI, 2026-11-14).

This subject shows each eye's first camera; an eye seen by several cameras has its others' values
in the Eyes tab, under each image ([5.1](#51-eyes-view)).

**All open at first** (the PI, for now: "we'll see how it looks"; **[open]**, 11): every group shows its rows
when the tab opens; clicking a group's header closes it. If the tab turns out too long, the parts
mostly for experts (each step, each camera's Place and lens, Rig, System) are the ones to start
closed.

**Search,** ready to type when the tab opens: every word must appear (as in Profiles' search), in a
setting's label, its help, its path, or the name of its group or step. While searching, groups with
a match open and the rest hide, with how many match; nothing found says so, and that only the
settings of what's in use are listed. Clearing the search shows the groups as they were.

**Changed only:** only the rows with the dot (a value that differs from what reset goes back to:
the profile's, or the default), with their groups. To see what was changed for this subject, or
before saving the profile.

**Two columns** when the window is wide enough (1000 points or more; the PI, 2026-11-14): whole
groups in each, split so the columns are as even as they can be; narrower, one column. A block's
rows start where its title's text starts, after the arrow, so they read as its own.

**The rows** are the ones used everywhere ([13.3](#133-setting-controls)). Settings read when
tracking starts are greyed while tracking, with the reason, as in the cards
([5.5](#55-settings-while-tracking)). Steps are added and removed in Data pipeline, and the
Settings view follows.

### 13.3 Setting controls

**Sliders stay the default** for a number with a range (the PI). What changes:

- **Sliders get − and +** (the PI: dragging is sometimes too rough for fine control), one at each
  end: `− ━━━●━━━━ +  58`. A press moves one step, the smallest change the value shows (one gray
  level for the pupil threshold); held, it repeats; Shift-click, ten steps. A run of presses is one
  edit, logged as one change, as the arrow keys are after clicking a slider. On a range, − and +
  move the end last used, drawn bold. A double-click still types a value.

- **Typed numbers:** some numbers aren't amounts but names: the network port (9010), which
  webcam (0, 1, 2), which monitor, a random seed. Nobody drags a slider to find port 9010, and the
  number next to one isn't "a bit more" of it. These are declared as typed (`ParamDesc::typed`) and
  shown as a box to type in, with − and + at its ends as a slider has them (the PI; built). Found: `remote.port` (until then a slider from 1 to 65,535),
  `source.webcam.camera`, `rig.screen.monitor`, the rendered eyes' `iris_seed`; a
  component's own are declared the same way as they come. A number without a range is a box
  already.
- **Named values:** a setting can name a value that means something special, shown as words in
  place of the number (`ParamDesc::named`): the rendered eyes' `threads` 0 is *All cores* (built;
  before, the help said it, and the row showed 0).
- **Lists of points** (2026-11-14, the PI: the lights were one line of numbers to type): a text
  that holds points, "40 -14 -24; 40 46 -24", declares its fields (`ParamDesc::points`: forward,
  left, up) and its units; the row shows the fields' names, a row of number boxes per point, each
  with a button that removes it, and **Add** (a copy of the last, to change). It's still stored as that text: profiles, scripts and the remote API are unchanged.
  No setting declares one now: the rig's lights are a list of their own (the next item).
- **The rig's lights** are a list of their own: per light its place (forward, left, up, in mm) and its **beam** in degrees, a button that removes it, and under them its
  **Aim**; then **Add**, which adds a light at the last one's place, pointing at the nearer eye, with the last one's beam, and says so in its tooltip. The Aim
  is one control (`draw_aim_control`), shared so that a camera's orientation can use it (not used there yet): a choice of *At the left eye*, *At the right eye*, *At the
  point between the eyes* and *Custom angle* over the stored yaw and pitch. Choosing an eye writes the yaw and pitch that point at it from the light's place; *Custom* shows the two
  numbers. The choice shown is the one the stored angles match (within a quarter of a degree), else Custom, so nothing but the angles is stored; a light that shows an eye
  keeps pointing at it when its place is edited, and a custom one keeps its angles. The rig's 3D view draws each light's axis, and its beam as faint lines about it, as it draws a
  camera's axis. Stored as the setting's text, "40 -14 -24 160 -20 37; 40 46 -24 -160 -20 37" (PLUGINS-SPEC 8.9.1).
- **Labels** are the declared labels, in words. Under a camera's block, a camera's settings are
  labelled without the camera: *ROI*, not *Camera0 roi x*.

**Groups.** Settings that are one thing are declared as a group of a kind, drawn as one row:

| Kind | Parts | The row |
|---|---|---|
| Rectangle | x, y, width, height | `x 120   y 80     400 × 300 px` |
| Size | width, height | `1280 × 720 px` |
| Point | x, y | `(320.0, 240.0) px` |
| Place | azimuth, elevation, distance (and roll) | `azimuth 20°   elevation −10°   60 mm   roll 0°` |
| Angles | yaw, pitch, roll | `yaw 0°   pitch 0°   roll 0°` |
| Range | min, max | a slider with two handles, `4–80 px` |

- **Every row's reset at its end** (2026-11-14, the PI: the arrows seemed to be only on sliders):
  a checkbox, a menu, a typed number or a group has its reset where a slider has it, at the row's
  right end, shown when the value differs.
- **One row:** one label, one tooltip (the group's help, then each part's), one dot, and one reset
  for all its parts. Where a row is too narrow for the part names (a card at the side), the boxes
  stand alone, each with its units, and the tooltip names them. Each part is a number box, dragged sideways or typed; right-click on a part
  resets that part only. A range is a slider with two handles, sliders being the default.
- **Set together:** a change to a group is one change: one settings version, one line in the log,
  checked as a whole before any part applies ([13.5](#135-what-the-core-needs)): a range's min at
  most its max always, and whatever check the group declares. The Cameras view's arrows used to
  set the ROI's four numbers one at a time: four versions, and a frame could run with the new
  width and the old x. *As built,* the interface keeps a rectangle on its camera's sensor (its
  boxes stop at the sensor's edges, and an edge moves back when a size grows past it), and the
  sources cut an ROI to the sensor, as before; no source declares a sensor check of its own yet.
  The ROIs and eye regions stay declared from 0 to 100,000, but are no longer sliders.
- **Resized, a rectangle keeps its center** (*as built*): changing its width moves its left edge by
  half the change, as the Cameras view's size sliders did.
- **The parts stay settings of their own:** `eyes.left.x` is still `eyes.left.x` in profiles,
  scripts, the remote API and the logs. A group is a declaration over them.
- **A group's named value:** an eye region with all parts 0 shows *Automatic*, with **Set** (it
  becomes the region in use, to change); a camera's ROI with all parts 0, *Whole sensor*, with
  **Set** (the whole sensor). A part's own named value shows in its box: a Spinnaker ROI's x and y
  at −1, *centered*.
- **A group's preview** (*as built*): each part keeps its own (the pupil's two radii each draw
  both circles, their own end bold), and the range shows the one of the handle in use: both
  circles, the end being dragged bold ([8.2](#82-subject-parameters)).
- **Everywhere settings are drawn:** the Settings view, the cards, System, Rig and Eyes. In the
  Cameras view, the ROI and the eye region become the rectangle row, found by their group (until
  then the view found the ROI by its settings' names, `roi.x`…; *as built,* by its group, though
  finding a camera's settings' prefix still looks for `roi.x` and `exposure` by name); its arrows,
  step, Center eye and Full sensor stay next to it (commands, not settings).

**The groups to declare** (all found on 2026-11-14):

| Group | Parts | Kind |
|---|---|---|
| `eyes.<eye>` | `x`, `y`, `width`, `height` | rectangle; all 0: automatic |
| `source.<name>.camera<N>.roi` (synthetic, rendered, Spinnaker) | `x`, `y`, `width`, `height` | rectangle in the sensor; Spinnaker's x and y −1: centered |
| `source.webcam` | `width`, `height` | size; default 1280 × 720 (below) |
| `source.rendered` | `width`, `height` (the sensor of a camera whose rig gives none) | size |
| `pipeline.head.skin` | `opening_width`, `opening_height` | size |
| `rig.camera<N>` | `principal_x`, `principal_y` | point |
| `rig.camera<N>` | `x`, `y`, `z`, `yaw`, `pitch`, `roll` | place (the pose) |
| `source.varjo.simulated` | `rest_yaw`, `rest_pitch`, `rest_roll` | angles |
| `pipeline.glints.blob` | `min_area`, `max_area` | range |
| the blinks step (`blinks.status`) | `min_duration`, `max_duration` | range |

**As built,** most groups have a path of their own, which `settings.reset` and
`settings.begin_edit` take: `source.webcam.size`, `source.rendered.sensor`, `pipeline.head.skin.opening`,
`rig.camera<N>.principal` and `.place`,
`source.varjo.simulated.rest`, and the glints' and blinks' ranges under their step
(`…area`, `…duration`); `eyes.<eye>` and the ROIs are as in the table.

**The pupil's size as two radii** (the PI): `pipeline.pupil.min_area` (px²) becomes
`pipeline.pupil.min_radius` (px), default 4 (today's 50 px² is a radius of 4.0 px). With no
conversion, everything that names `min_area` changes with it: the pupil stages and Center eye (which
finds the eye with them), the preview shorthands (*size-area* goes: one range, both ends radii), the
tests, the Python client's test, the docs. A
profile that sets `min_area` reports it as unknown.

**The webcam's size** is what to *ask* the camera for, not a size it must have: the camera gives
the size it has nearest, and the source uses what it got (`source.describe` says it, and the
Cameras view shows it). 1280 × 720 is the common HD size ("720p") that nearly every webcam offers,
not one model's. Until 2026-11-14 the settings were 0 by default, and 0 meant "ask for 1280 × 720", so the rows
showed *0 px*. The default becomes 1280 × 720 itself, and 0 goes: it was a second way to write the
same size (built). When the camera gives another size, the row says so ("asked 1280 × 720, got 640 × 480").
Later, a menu of the sizes and rates this camera offers, listed on demand (*Look for sizes*, as the
Teledyne source's *Look for devices*), since a camera is only taken at Start ([4](#4-setup)).

### 13.4 Adding to the Data pipeline

Before 2026-11-14 one card, *Add a step*, started with Sources and Sinks (mostly text, their buttons greyed:
not built yet), then every component not in use with its whole description, five or six lines each:
finding one means scrolling. This takes in the backlog's *one add button per kind* (the PI,
2026-11-11), with a search and one line per component.

```
ADD    [ Sources | Tracking | Calibration | Analysis | Sinks ]
[ Search: a name, what it does, what it gives…   ]

WHOLE FRAME ─────────────────────────────────────────────────────
Face (MediaPipe)        The face, its landmarks and the head's…[+ Add]
EYE IMAGE ───────────────────────────────────────────────────────
Iris size (typed in)    Pixel size from the iris's width         [+ Add]
‹component›                Needs ‹input› first: add ‹step›          [+ Add]  (greyed)
▸ In use: add another
```

- **One add button per kind** (the PI, 2026-11-11): **+ Source**, **+ Tracking step**,
  **+ Calibration**, **+ Analysis step**, **+ Sink**. Each opens the card at its kind; the segments at
  the top switch kinds. *As built,* they're a row under the diagram, in the order the data goes, not
  at the end of each band: the calibration and analysis bands are drawn only when they have a step,
  and a button must be there before the first one is added. With the Plugins tab ([PLUGINS-SPEC 21.5](PLUGINS-SPEC.md#215-the-plugins-tab)),
  each lists only plugins that are on.
- **Sources** and **Sinks:** what's there now and where to change it (the source from its box), and
  one line each saying that adding another comes later (the PI: segments now).
- **Search** across every kind: every word, in the component's name, its short line, its description,
  and the names of what it reads and produces ("torsion" finds the torsion step and the torsion
  reference). While searching, the results of every kind, each with its kind.
- **One line per component:** its name, its short line, and **Add**. Clicking the row opens its whole
  description under it, one at a time, with what it reads and produces; hovering shows the
  description too. Tracking is split as the diagram is: whole frame, eye image.
- **Needs something first:** within its kind, after those that can be added, greyed, the short
  line replaced by what it needs, in amber ("Needs Face landmarks first"); opened, the row says
  which step to add first.
- **In use,** folded at the end of its kind: *Another* adds a second copy of a stage, with its own
  settings; a calibration or analysis component runs once and says *In use*.
- The note that a step's component is swapped in its card (*Component*) stays, one line at the end.

**The short line:** a third description next to the two of
[PLUGINS-SPEC 11.2](PLUGINS-SPEC.md#112-two-levels-of-description): what the component gives, in at
most 60 characters ("Pixel size from the iris's width"), declared with the others
(`describe(name, summary, user, developer)`) and in `components.describe` as `summary`. Not the first
sentence of the user description, cut: those run long. Used here
and in the Settings view's step rows; a line that doesn't fit its row ends in "…". Every component has one.

### 13.5 What the core needs

- **Groups in the declarations:** `Settings::declare_group` over settings already declared, with
  its kind, label, help, parts, named value and an optional check of the whole (`GroupDesc`); a
  group of per-eye settings is per eye (one group per eye, and per view). Each part's declaration
  names its group, so `settings.describe` gives it with each part
  ([ENGINE-SPEC 5.5](ENGINE-SPEC.md#55-settings)): `"part": "width", "group": {"path":
  "eyes.left", "kind": "rectangle", "label": "Left eye region", "parts": [{"part": "x", "path":
  "eyes.left.x"}, …], "eye_camera": "left"}`. A rectangle on a sensor names its camera (`camera`:
  a camera's ROI), or the eye whose camera it is (`eye_camera`: an eye region).
- **Several values as one change:** `settings.set {values: {path: value, …}}`, and `Settings::set`
  with several: one version, one line in the log, checked as a whole (each part's own check, then
  the group's), all applied or none, the reply saying why. `settings.begin_edit` and `end_edit`
  take a group's path, for a drag that moves all its parts.
- **Typed numbers and named values** in the declaration and in `settings.describe` (`"typed":
  true`, `"named": [{"value": 0, "words": "All cores"}]`).
- **The short line** in the component's declaration and in `components.describe`.

ENGINE-SPEC 5.5, PLUGINS-SPEC 10 and 11.2 and [remote.md](../remote.md) describe them.

### 13.6 Testing

- **The core** (`test_settings`, `test_client`): a group's change is one version and one notice; a
  bad value, a range with its min above its max, or a group's own check refuses the whole change;
  a group's path edits and resets all its parts; groups, typed numbers and named values go to JSON
  and back; `settings.set {values}` and `settings.reset` of a group through the commands.
- **The declarations** (`test_component_catalog`): the eye regions, the pupil's size, the synthetic
  cameras' ROIs and the target screen's typed number are declared as 13.3 says, and every component
  has a short line of at most 60 characters.
- **In the app,** with screenshots (`--settings`, `--search`): the Settings view on synthetic eyes,
  rendered eyes and a webcam profile; a search that finds a setting in a step closed by hand, and one in
  System; Changed only; the Add card at each kind, and with a search; the Cameras view's ROI row;
  the pupil's size range in the Eyes tab, with its preview.

### 13.7 Answers

The PI, 2026-11-14:

1. **The Plugins tab** goes second: Profiles · Plugins · System · Tracking · Rig · Data
   pipeline.
2. **Settings opens at Profiles.**
3. **Typed numbers:** yes. And sliders get − and + too, for fine control: dragging is sometimes
   too rough ([13.3](#133-setting-controls)).
4. **A camera's rig numbers** are in its block in the Settings view (*Place and lens*).
5. **All open at first,** for now: "we'll see how it looks" ([13.2](#132-the-settings-view)).
6. **Sources and Sinks** are segments of the Add card now.
7. **The webcam's size:** the PI asked whether 1280 × 720 is one webcam's. It's the common HD size
   nearly every webcam offers, and only what's asked for: the camera gives its nearest (13.3). The
   default becomes 1280 × 720 and 0 goes, unless the PI says otherwise.
8. **The tab's name:** *Tracking* (it was *All settings*).

## 14. Debug

**Status:** built 2026-11-21 (the PI: *"a debug image to see the undistorted iris over time"*;
*"Those images should not take any cpu and only be active in debug mode, a main system setting.
And they are only available locally I think."*).

- **Debug mode** (`debug.mode`, off) is a system setting, first in Settings · System, in its own
  group, *Debug*. It's this computer's, like the folders ([SPEC 13.2](SPEC.md#132-layers)):
  profiles neither keep nor reset it, and the app remembers it for its own engine.
- While it's on, the tracking screen has a fifth tab, **Debug**, after Monitor
  ([3](#3-screens)). Turned off, the tab goes (the Monitor shows if it was open).
- The tab shows the **debug images** the steps in use declare
  ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)): each eye in a column as in
  the Eyes tab (the right eye on the left, unless `ui.eye_order` says by name), its first view, with
  the newest frame an image was made on beside its name; under each step's name, a header per
  image, its title, its help on hover. **Each closed at first:** an image is made only while its
  header is open (the app asks for it every frame it draws it); closed, it stops within a second.
- An image is drawn across the column, each row as tall as the step says (the iris unwrapped in
  its true proportions), its values from the declared black to white in gray, or from its own
  darkest to its brightest when the step asks (`stretch`), NaN (not seen) in a dull red.
  Hovering one shows its column, row and value, and a line at the same place across the step's
  images of that eye, to compare them column by column.
- **Only on the computer that tracks:** connected to an engine elsewhere, the tab says so.
- The first: *Torsion (iris pattern)*'s three ([PLUGINS-SPEC 8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)):
  the iris now in gray, the iris now as compared, and the reference as compared.
- *Not built:* the images steps give each other ([PLUGINS-SPEC 3.2](PLUGINS-SPEC.md#32-images))
  and plugins' own panels in this tab; frame-set, calibration and analysis steps' debug images.
- **Checked in the app** (`--view 4 --debug-open`, with `debug.mode` set): the *Demo video*
  profile, both eyes, the three images, the left eye's lid and a glint in dull red; the rendered
  eyes (their eye model and reference from a run of `test_debug_images`), the iris's radial
  fibres straight down every image, a glint in dull red.
