# OpenIris 2: user interface specification

**Status:** implemented on `main`, Calibrate included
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
| **Run** | Most of the session, usually recording | Watch that data is good | Traces, detected events; cameras only at a glance |

## 3. Screens

```
             ┌─────────┐   Start    ┌───────────────────────────────────────────────┐
             │  Setup  │ ─────────► │  Tracking                                     │
             │ (idle)  │ ◄───────── │  [ Cameras | Eyes | Calibrate | Monitor ]     │
             └─────────┘    Stop    └───────────────────────────────────────────────┘
```

- **Setup** exists only while idle. When tracking starts it is **gone completely**: no profile
  picker, no source list. Stopping returns to it. [D298](../decisions/298-the-interface-follows-the-session-setup.md)
- **Tracking** has four tabs, in the order a session goes: **Cameras** (the rig: what
  each camera sees, its image and settings), **Eyes** (the tracking on each eye: its subject
  parameters, [5](#5-cameras-and-eyes)), **Calibrate** ([12](#12-calibrate)) and **Monitor**
  ([6](#6-monitor)). You switch between them freely at any time, recording or not. Re-adjusting in
  the middle of a session (the subject moved, the lighting changed) is common enough that it must
  not mean going back through a guided flow. [D387](../decisions/387-four-tabs-while-tracking-in-the.md)
- **One layout for a tab.** A tab is three parts: its **actions**, buttons on the tabs' row to the right of the tabs, after a
  divider, that change when the tab changes; its **main area**, the large displays; and an optional **Advanced** drawer on the right,
  with every setting of the tab, scrolling by itself so the main area stays in view. One **Advanced** button (a panel icon) at the right
  end of the tabs' row opens and closes the drawer, with a **?** (Help) button at its right that explains what the screen is for and what to do on it, and **each tab remembers its own state** in the app's preferences
  (`advanced_open`, never in the profile), closed at first. A tab with no drawer shows no button. Explanations are hover hints
  (half a second), not lines on the page. Eyes, Calibrate and Cameras (its *Center eyes* action and Help; no drawer yet) are on it; Monitor is not yet. Help sits at the right end, after Advanced. In the code a tab supplies
  three draw functions (`ViewParts`: actions, main, advanced). [D591](../decisions/591-every-tab-has-actions-on-the-tabs-row-a-main-area-and-an-advanced-drawer.md)
- In **debug mode** (a system setting) a fifth tab, **Debug**, comes after Monitor
  ([14](#14-debug)).
- Starting tracking opens **Eyes** (the cameras' view, the first tab, is rarely needed). Starting or stopping a recording **does not
  switch tabs**. [D299](../decisions/299-tabs-switch-freely-at-any-time.md)
- Tabs and views switch by clicking; there are no keyboard shortcuts for them.
- The Setup screen and the tabs share the [always-visible](#7-always-visible) top bar and status
  bar.
- **A window on another computer's engine** (`--connect`) must not pass for a local one. A band
  across the very top, above the top bar, is **teal** and says *Remote: this window controls the
  engine on host:port*, with **Disconnect** at its right end; the window's title ends *· remote:
  host:port*. The band is the only thing added: the top bar is as busy as it was, and Disconnect
  is not beside Stop, where a slip would let go of the engine instead of stopping it. A local
  window has no band.
- **Disconnect** closes the window. The window has no engine of its own, so there is nothing to go
  back to; the engine, its tracking and its recording **go on running**, and its unsaved profile
  changes are the engine's, not lost. Connect again with `--connect`. *Not built:* a start screen
  to choose another engine without restarting the app.
- **When the engine can't be reached** (it stopped, the network dropped) the band turns **red**
  (*No connection to the engine on host:port: reconnecting…*), the state pill reads *Offline*, Rate
  and Latency show –, the top bar's buttons and fields are disabled (hovering says why), the keys
  do nothing, and the body is dimmed under a cover that names the engine and says it is the last
  state received. Disconnect stays. The window looks for the engine every second and, when it
  answers, fetches everything again and carries on with the engine's state, which may have changed
  (a new engine is idle). An engine that comes back speaking another protocol is not connected to,
  and the band and cover say so.
  [D574](../decisions/574-a-remote-window-says-so-in-a-band-and-dims-itself-when-the-engine-is-lost.md)

## 4. Setup

Shown only while idle. **Only the profile**: the start screen has the profiles with **New** and
**Edit** beside them, the selected profile's description, the source it uses, a big **Start**, and
**Play** and **Process** side by side under it (a recording or videos in place of the cameras,
[SPEC 16](SPEC.md#16-offline-processing)). Settings is in the menu; Edit opens it on the profile.
[D389](../decisions/389-the-start-screens-profiles-one-dropdown.md)

**The Play dialog** (Play and Process open the same one: a dialog with a title bar and a close button, centered across the window near its top, 680 px wide, Esc or the X closing it; what doesn't fit its height scrolls) says what
a file holds before it plays. *A recording*: the path, and under it, once the path stops changing, what
the engine says of it (`playback.inspect`: nothing is parsed in the window): a frame of each camera
(its middle frame) with the camera's name, what it sees and its size and rate; the kind of file (an
OpenIris 2 recording or a plugin's); its length in frames and seconds; when it was recorded and by which
version; the profile it was recorded with; what it holds (the videos alone, or samples and events with the
number of marks); whether it was calibrated, and by which models, or that its calibration is empty; and whether
it has steps of its own, or that they are empty. **With its own steps and settings** is off, with a tooltip saying why, for a file
that has none (another program's recording). A recording that can't play (a version this build doesn't
know, a missing video, a folder that isn't one) says why in red, with what is known of it, and
**Play** is off. *Videos, one per camera*: each camera's row shows its video's first frame, size, rate,
length and size on disk, or in red why it can't be read. Nothing is read while a path is being typed, and
the engine asks the files, never the window.
[D607](../decisions/607-the-play-dialog-says-what-a-file-holds-before-it-plays.md)

**A video-only profile** ([SPEC 13.1](SPEC.md#131-profiles); the EyeLink ones) has **Start** off while no file is open, and its
tooltip says why (the engine's `start_refused`: "This profile can only play files … open a file to process it"); so are the
calibration buttons that would start tracking first. **Play** and **Process** work as for any profile, and with a file open
Start is as usual. [D617](../decisions/617-a-video-only-profile-plays-files-and-never-starts-live-tracking.md)

**A profile with a step whose component isn't here** ([PLUGINS-SPEC 21.4](PLUGINS-SPEC.md#214-where-an-off-plugin-goes))
loads all the same, so it can be changed: a red line under the source says it can't start and
why ("eye_model.manual isn't available"), Start is off (its tooltip says the same), loading says
so, and Edit opens the Data pipeline on that step. There it's a box with a red border, *Not
available*, in its list's place; its card says why, offers **Replace with** (any component of its
list) and **Remove this step**, and that its settings are kept and saved with the profile.
[D395](../decisions/395-a-profile-with-a-step-whose-ui.md), [D176](../decisions/176-a-profile-with-a-step-whose.md)

**The profiles: one list.** One dropdown, the width of the card: [D388](../decisions/388-the-start-screens-profiles-simplified.md), [D389](../decisions/389-the-start-screens-profiles-one-dropdown.md)

- **Closed,** it shows the profile in use ("Default setup (synthetic eyes)" with none): the last
  one used, loaded again at start ("loading…" while it loads).
- **Open:** a search field, then one list: every profile, grouped by who brings
  them: *This recording*, *Yours*, *Demo* (the core's: the basic synthetic eyes at 1000 Hz, the rendered eyes with one camera for both eyes, one camera per eye and one camera on one eye, and *Torsion video*),
  then each plugin's under its title (*Varjo headsets*,
  *Teledyne cameras*, *Webcam*…), from `profile.list`'s `plugin`
  ([PLUGINS-SPEC 22.4](PLUGINS-SPEC.md#224-profiles-from-plugins)). The profile in use (the last one
  used) is marked, and the list opens scrolled to it. No "used most" rows and no count: the list is
  the same each time. Typing in the search field shows every match, grouped. A profile of
  yours the app can no longer read (a format that's gone) isn't listed. Settings · Profiles
  groups them the same way ([13.1](#131-the-tabs)).
- **New** beside it: a name and a camera type, then a profile of yours made from scratch: that camera type with the rig it gives when
  it is chosen ([PLUGINS-SPEC 8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)), no steps, every other setting
  its default, nothing of the profile in use; and Settings opens on its Data pipeline to add the steps. **Copy**: a name, then a copy of the
  profile in use under it, yours, and Settings opens on its Data pipeline to change its source and steps. A name already used is
  refused. **Edit**
  opens Settings on the profile in use, on its Rig (on the step, in its Data pipeline, when a step's component isn't here),
  built in or yours: a built-in one
  stays read-only, so what changes is asked about when Settings closes: saved as a new profile, named after it
  ("…, mine") to start with. Settings changed while a built-in profile is loaded (the subject parameters
  while tracking) stay unsaved changes, and quitting offers to save them as a new profile.
  [D391](../decisions/391-built-in-profiles-stay-read-only.md), [D421](../decisions/421-rig-and-eyes-details.md)

**When profiles are saved:** only when asked. New writes the copy at once; Save and Save as in Settings · Active profile; and three questions. **Quitting** with
unsaved changes asks Save (Save as new profile for a built-in one), Quit without saving, or
Cancel. **Closing Settings** with changes made while it was open asks the same: Save, **Keep
unsaved** (Settings closes, the changes stay in use and quitting asks again) or Cancel (back to
Settings); changes from before it opened (the subject parameters in Eyes) don't ask by themselves.
A camera calibration is a change to the profile like any other: applying it puts the lens and pose in the
rig, which is the profile's, so they are unsaved until the profile is saved. Closing the calibration's
tool asks nothing: Settings · Active profile says how many changes are not saved, and closing Settings or quitting
asks the question above; the iris's and the dot grid's *Apply* each say in a toast that the profile has the change.
Saved on their own, outside profiles: the plugins that are on, this computer's folders, the last
profile and the start counts.
[D391](../decisions/391-built-in-profiles-stay-read-only.md), [D422](../decisions/422-a-camera-calibration-is-a-change.md), [D573](../decisions/573-camera-calibration-is-a-tool-of-the-rig-calibrate-keeps-a-notice-and-a-quick-popup.md), [D251](../decisions/251-rig-kept-with-the-profile.md)

While a file plays
in place of the cameras ([SPEC 16](SPEC.md#16-offline-processing)), the source line says what
("The recording demo in place of the cameras", and whether this profile's steps or its own process
it), with **Reprocess** and **Back to the cameras**. While a recording is open the profile list
starts with *This recording*: **As recorded**, its own steps and settings.
[D354](../decisions/354-videos-and-recordings-play-in-place.md)

**Hardware is taken only at Start.** Choosing a profile or a source never opens a camera: a
camera source opens its device when tracking starts and gives it back when it stops
(`FrameSource::open()` / `close()`). Starting runs in the background; until the first frames
arrive the window shows a spinner and "Starting the camera…" (for a webcam; "Loading the sample
videos…" for the demo video, "Starting…" for the others) (opening a camera can take seconds,
and macOS asks for access the first time). If the camera can't be opened, a notice says why and
the app goes back to idle. A live camera never ends by itself: a failed read is retried, and only
5 s without frames is an error. [D320](../decisions/320-hardware-is-opened-only-when-start.md), [D323](../decisions/323-a-live-camera-never-ends-a.md)

The app remembers the last profile loaded and loads it again when it starts (in its preferences,
`~/Library/Application Support/OpenIris2/preferences.json` on macOS, `%APPDATA%\OpenIris2` on
Windows, `~/.config/OpenIris2` on Linux). If it can't be loaded (deleted, a camera unplugged), a
notice says so and the default setup is used. [D318](../decisions/318-the-last-profile-loaded-is-remembered.md)

**Settings** is one window whose tabs follow the data from camera to file (also opened while
tracking). (The tabs are Profiles · Active profile · Plugins · System, 13.1; it opens from the ☰ menu,
at the Active profile's Rig, and from the start screen's **Edit** (at the Rig) and **New** (at the Data pipeline); there's no Tools
menu. The recording settings, in System and in the Recording box, end with **Open recordings
folder**, then the warning when a cloud service syncs it or it's on a USB drive.) It can be moved out of the main window. Each step's card holds its
component and its settings: its own, at the step's address, and its family's shared ones (the pupil threshold) in
the card of the last step that uses it. Steps change while idle or tracking (while tracking the live side is made again for them, SPEC 7.3), not while recording or calibrating. Only the settings of what's
in use appear: a component that no step uses (another source, a pupil finder not chosen), or one of
a plugin that's off, keeps its values but isn't shown; so do the *Eye regions* (each eye's region by
hand) when a step finds the eyes every frame (a webcam's face step). The tabs
([13.1](#131-the-tabs)): **Profiles · Active profile · Plugins · System**. *Profiles* is the library to choose
from; *Active profile* is the profile in use and four views of it: the graphical **Rig**, **Eye model**, **Data pipeline** and
**Details**; Settings opens on it. Settings that are one thing (a rectangle, a range) are one row
([13.3](#133-setting-controls)).
[D392](../decisions/392-settings-profile-plugins-system.md), [D317](../decisions/317-only-the-settings-of-what-is.md), [D323](../decisions/323-a-live-camera-never-ends-a.md)

- **Profiles** ([13.1](#131-the-tabs)): the library. The list and the page of the one selected, as the Plugins tab has them
  ([PLUGINS-SPEC 21.5](PLUGINS-SPEC.md#215-the-plugins-tab)): on the left a **search** (every word, in the name or the description) and every profile, one line each, by
  who brings it (each listed once); on the right the selected profile's page: its name, who brings it, its description whole, its camera type (once it is in use; the summary below names the source for any),
  how many times it was started, what it needs that is off, **What it holds** (a few lines read from the profile's content with `profile.read`, whichever profile it is, without loading it: the cameras, with what each sees, the lights, and the display; the eye model with its globe radius; the camera type and the steps of the pipeline, calibration and analysis by title; no thumbnails), and the actions: **New**, **Copy**, **Export…**, **Load…** and, for yours, **Delete…**.
  Each row begins with a **radio button** that marks the profile in use; pressing it on another row loads that profile (what choosing in the start screen's
  list does; a double click on the row is the same)
  (commands `profile.load`, `profile.new`, `profile.save`, `profile.export`, `profile.import`, `profile.delete`; renaming is in Details).
  **Copy** makes a new profile of yours from the one selected, whichever it is (`profile.read`, then `profile.import` under the new name; the one in use is copied with its unsaved changes), loads it and opens its Data pipeline; a name already used is refused. **Export…** writes only the profile in use, so for another one it asks to mark it in use first ([D587](../decisions/587-the-profiles-page-summarizes-the-rig-the-eye-model-and-the-pipeline.md)). While tracking, the list can be read
  but nothing that changes the profile can be pressed: *Stop tracking to change the profile.* Editing a profile is: mark it in use, change things in
  Active profile, Save. **Export…** writes the profile in use, unsaved changes (and the description as written now) included, to one JSON file chosen in
  the system's dialog (a built-in one as a copy); **Load…** reads such a file (any version the app opens), puts a copy in
  yours and loads it: a name already there asks *Replace*, *Keep both* ("Name 2") or *Cancel* (a built-in name only
  *Keep both*); a file the app can't read says why and changes nothing. With the engine on another computer the file is on
  this one (`profile.export`, `profile.import`). [D581](../decisions/581-profiles-export-to-one-json-file-and-load-from-one.md)
  Built-in profiles are read-only: Save as… a new name. A profile that uses a
  plugin that's off, built-in or yours, is marked with what it needs (*(needs Varjo headsets)* after its name), and marking it in use asks to turn that on first; the profiles a plugin brings are not
  listed while it is off
  ([PLUGINS-SPEC 21.4](PLUGINS-SPEC.md#214-where-an-off-plugin-goes)). [D584](../decisions/584-a-profile-that-uses-an-off-plugin-is-listed-marked-built-in-or-the-users.md), [D586](../decisions/586-settings-has-profiles-the-library-and-active-profile-the-one-in-use.md)
- **Details** (after Data pipeline, in Active profile; [D580](../decisions/580-a-profile-has-a-fourth-view-details-its-name-and-its-description-written-in-the-app.md)):
  what the profile is. **Name**: yours, a text box and **Rename** (`profile.rename`; the file is renamed with it); a built-in
  profile's, as text, with why it can't change. **Description**: a multi-line box, applied when it is left (`profile.describe`);
  it is the start screen's hover help, an unsaved change like any other, and written by Save (a built-in profile's copy keeps
  it). **About**, read only: who brings it (you, OpenIris 2, a plugin) and its camera type. Nothing else of a profile is typed
  here: its steps, settings, rig, record list and Monitor panels have their own places.
- **Rig** ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration)), before Data pipeline:
  the hardware's geometry, drawn in 3D with its measurements, and edited there: the rig drawn in 3D
  on the left (the head and the eyes, dashed, where eyes
  usually are, no subject's exactly, and this subject's, solid, where the 3D eye model found them,
  PLUGINS-SPEC 8.12; the rig's frame at the point between the eyes, an arrow for each axis toward
  its positive side, +x forward, +y right, +z down; each camera a small body at its pose with a pyramid for what it sees (its sensor and focal length)
  and a tab on its top for its image's up, and its line to the eye it sees, dashed through a mirror (the body too),
  where its image in the mirror is; each light a cone along its axis, its sides at its beam, and an arrow along the axis; the
  shapes and the signs of the angles are in the drawing's tooltip (PLUGINS-SPEC 8.14), and the text on it is only what is needed: L and R at the eyes, x, y and z
  on the axes, a camera's number, the screen's distance (from the cornea's tip, as a distance of the rig is shown: D527; the axes start at the point between the typical corneas' tips); the screen straight
  ahead with each eye's line of sight to its center; head-fixed parts in the accent color,
  world-fixed in amber), turned by dragging, zoomed with Ctrl (Cmd) and the wheel, moved by
  right-dragging, double-click to see it all, with buttons over its corner for the view to look
  from: **Reset** (all of it in sight), **Front**, **Side** and **Top**; as tall as the column
  shows, the wheel alone scrolling the page. Under it, scrolled to, a switch, **Renders** or **Cameras** ([D585](../decisions/585-the-rig-sets-how-the-cameras-run-modes-frame-size-rate-exposure-gain-and-which-previews.md)): **Renders** (the first) is **what every camera would see**, all together; **Cameras** shows each camera's own image as it is now (while tracking; else "No image") and asks for no render. The renders are: a typical subject's eyes looking at the screen's center,
  drawn with the rig as it is by a component that simulates eyes, each camera where its pose puts it and
  aimed where it points, the eye centered or not, again whenever the rig changes; as if
  facing the subject, the right eye's cameras on the left, each framed in its eye's color and
  labelled ("Camera 3 · right eye"); in one row when they fit, else a row per eye. Clicking one
  scrolls to its camera's card and marks it. On the right, first, a **Camera calibration** card: how the
  cameras are known, said for the whole rig, the two ways to calibrate every camera at once (*By
  the iris*, *With the printed dot grid*; off while an eye calibration runs, with **Stop calibrating** beside them) and **Forget** (below, *The camera calibration tool*); when
  tracking is stopped, a way starts tracking itself (the cameras must be live) and opens its tool once a
  frame is in. Then a **Cameras** card (what every camera shares; its caption says so) ([PLUGINS-SPEC 8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)):
  the **Camera type** (the profile's type's title, read only: one type for all the cameras, chosen with the profile), then how the cameras run,
  the settings by their standards ([D538](../decisions/538-standard-settings-the-core-declares-what-components-share.md)): a **Mode** drop-down of the typical modes the
  camera type declares (a frame size and a frame rate, *1280 × 720 at 30 Hz*, picked together; a type with none shows no drop-down) with **Custom** last, which shows the
  **Frame rate** and one **Frame size** for all the cameras as numbers (a type with no modes shows them always; every camera runs the same mode, an edit sets all); a camera's frame size is the size asked of it or, for a camera
  with a window, that window's width and height (0: the whole sensor); the mode in use is the one every camera's size and the rate match, else Custom; the rate is off while tracking.
  **Camera sync** (*hardware synced* or *free running*; only with several cameras and a source that can say: Spinnaker) follows the mode. Each camera's own card has its **Exposure** and **Gain** (the exposure is only here; the gain is also in the Cameras tab, beside the image: one setting, two places). The exposure's automatic value, where the source declares one (Spinnaker: 0, *as long as the frame rate allows*), reads in words in its slider; the synthetic cameras declare none and show a plain slider. The cards are told apart by a darker gray and a subdued bar down the left edge: green for the cameras (the drawing's color for them), amber for the lights. How many cameras there are is changed with **Add camera** (one more, the last, as the declared default camera: 50 mm in front of its eye, through a mirror) and **Remove camera** (the last; the others keep
  their numbers), both off while tracking and while a file plays (its cameras are the file's) and at the type's limits (the synthetic eyes
  two, a headset two, a webcam one), with the reason on hover. To start from another rig, copy its profile. Add camera and Add light are buttons over the drawing's corner, beside the view buttons, since what they add is drawn there; each card has its own Remove. The Rig tab's text says that a camera or a light that sees the eye through a mirror is placed at its virtual position (the mirror's image of it). Then a card per camera: the distance and the
  size of a pixel at each eye it sees, then its settings (what it's fixed to, the mirror (it flips the frames back) and its rotation (0, 90, 180 or 270°: it turns the
  frames before anything sees them, in the same pass, PLUGINS-SPEC 8.9), its place,
  the lens; the lens's center and distortion folded); then the eyes and the lights (the
  distance between the eyes, the lights and what they're fixed to: the rig's, not a camera's); then
  the **Screen** (the same numbers as Calibrate's *Targets are shown on*), in three cases. A display
  of this computer: the display to choose, the distance and the width (0: as the display reports
  it), and under them the display's resolution, its size and where the size comes from, with
  **Identify displays**, which flashes each display's number, the targets' marked. A source that
  draws the targets itself (a headset): no display and no resolution, still the distance and the
  width. *Not built:* a remote display (a connected client serves as the display, with an error and
  a reminder to connect one when none is; the API lists the displays and their resolutions, and
  flashes their numbers). The display to choose is also in Settings · System (*Display for the
  targets*). Then a **Head** card: how far a subject's head may be from where the rig puts it, six rows (forward, left, up in mm;
  yaw, pitch, roll in deg), the width of the eye model's prior on each (`rig.head_tolerance.*`, PLUGINS-SPEC 8.5.3), 0 holding that dimension.
  What's typed here is part of the profile: saved with it, an unsaved change until then (a built-in
  profile: *Save as…*). **Each number's reset arrow goes back to the profile's number** (the declared default for one the
  profile gives none): the rig is the profile's, and nothing in it is the source's (PLUGINS-SPEC 8.15). The engine gives it as what
  reset goes back to (`settings.describe`'s `profile`, `profile.status`'s `values`), as for a profile's values. There is no button
  that resets a whole camera's numbers, or the eyes' and lights', at once: a rig is started from a profile that has one (*Copy*), and
  `rig.reset` is a command that puts a camera's back as the profile has it.
  [D81](../decisions/081-settings-rig-draws-the-rig-in-3d.md), [D189](../decisions/189-settings-rig-does-not-draw-a-head.md), [D402](../decisions/402-rig-drawing-kept-large-wheel-zooms.md), [D371](../decisions/371-rig-every-cameras-view-together.md), [D264](../decisions/264-head-tolerances-in-the-rig-settings.md), [D421](../decisions/421-rig-and-eyes-details.md), [D251](../decisions/251-rig-kept-with-the-profile.md), [D424](../decisions/424-camera-mounting-rotation-and-what-shows.md)

**The camera calibration tool** (the only place cameras are calibrated; [PLUGINS-SPEC 8.14](PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
(d)): a way of the card opens in the place of the Rig's left column, the 3D view and the cameras' previews, which come
back when the tool is closed; the right column's cards stay (what changes in them shows in the tool at once). Both ways
look alike: the way's name as the title, what to put where the eyes go ("Put the subject, or fake eyes, at the
expected position, 38 mm from each camera, looking into it" / "Put the printed page at the expected position, facing the cameras"),
the steps, and **Close** (nothing is changed until *Apply*; a toast says the profile has the change and Close follows it).
*By the iris* is one step: each camera's image held large, a circle about each pupil (the iris found proposes it; its edge
dragged, its width typed, *Iris width in the image, px*), the rig's distance from the camera to the front of the eye
(changed in the camera's card, not here), **Hold another frame** and **Apply**. *With the printed dot grid* (the old
OpenIris's camera calibration, its page and manual unchanged) has its three steps
(*1 What's needed › 2 Views of the page › 3 Results*, the one open in the accent color), each step's content scrolling above
its buttons. *What's needed*: why the page isn't tilted; *1. The page*, how to print it, and **Open the printable page
(PDF)** (the old OpenIris's website, in the browser); *2. The printer's scale*, *The horizontal ruler measures, mm* and *The
vertical ruler measures, mm* (150 each to start), with what they say ("0.45 % larger across, as designed up and down"; amber past
2 %: "was it printed at 100 % (Actual size)?"); *3. Where it goes*, *The eye's center of rotation behind the page, mm* (10);
*4. The steps*, the stage or spacers, and *From the camera to the page, if one position only, mm* (the rig's to start); *Fit the
lens's radial distortion (k1)*, on; **More in the user manual**; **Next: the views**, *Cancel*. *Views of the page*: each
camera live, a few times a second, side by side, its dots circled (green when it can use them, amber when not) and the grid's
center a red cross, a line under each ("The left eye's camera: grid A, the left eye's; 412 dots, 21.3 px apart: ready", or why
not); *Page position, forward, mm*, *Frames to average* (20), **Capture** (the frames averaged, the view kept; greyed with why
while no camera sees a grid it can use or tracking is off); a table of the views (position, each camera's dots or why it wasn't
used, *Remove*); **Calculate**, *Back*, *Cancel*. *Results*: per camera its grid and views, then *Error of the fit* (px, µm at
the page, each view's), *Pixels per mm at the page*, *Focal length*, *From the eye's center*, *Seen from the eye*, *Head's up in
the image* and *Radial distortion k1*, each with ± its standard error ("assumed" when every view was at one position), a note on
what ± is and what isn't measured; **Apply** (greyed while a camera can't be calibrated), *Back to the views*, *Cancel*. Applied,
the tool closes and the 3D view is back, drawn with the new lens and pose. Tracking over closes the tool. While a tool is open
a way can't start another, and the Rig's other tabs stay usable. When the tool was asked for from Calibrate (*Set up the
cameras…*, [12](#12-calibrate)), closing it, by *Close*, *Cancel* or *Apply*, closes Settings and shows Calibrate again,
with the eye calibration ready; closing Settings does the same.
[D573](../decisions/573-camera-calibration-is-a-tool-of-the-rig-calibrate-keeps-a-notice-and-a-quick-popup.md), [D409](../decisions/409-the-cameras-card-calibrate-by-hand.md), [D249](../decisions/249-with-the-printed-dot-grid.md), [D254](../decisions/254-camera-calibration-is-for-the-whole-rig.md), [D413](../decisions/413-targets-counted-typed-in-opens-the.md), [D421](../decisions/421-rig-and-eyes-details.md), [D422](../decisions/422-a-camera-calibration-is-a-change.md)
  - *Not built:* a scene camera's and a chin rest's outlines in the drawing; each number saying
    where it came from (typed in, the source, a headset that knows its cameras, or the camera
    calibration tool, with its date). [D81](../decisions/081-settings-rig-draws-the-rig-in-3d.md)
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
    outside a box is the calibration targets. [D338](../decisions/338-the-tracking-tab-opens-with-a.md)
  - **What can change while tracking:** settings apply live, except those read when tracking
    starts, greyed while tracking (hover says why). Remote control's are read when the app
    starts: tagged **after restart**. The source changes only while stopped; the steps also while tracking, not while recording or
    calibrating (SPEC 7.3). So does a camera's rotation: the live side's data is made again
    ([SPEC 7.3](SPEC.md#73-paths-and-threads)); a rotation or a mirror a person changes forgets the
    models and turns the eyes' regions with the image. The rig's lights (`rig.lights`,
    `rig.light<N>.*`, `rig.lights_fixed_to`) change while tracking too, not while recording or calibrating; a fit on
    the glints is forgotten when a person changes them.
    [D425](../decisions/425-steps-and-a-cameras-rotation-change.md), [D428](../decisions/428-the-source-is-not-changed-in.md)
  - **Sinks** ([PLUGINS-SPEC 3.8](PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients)):
    a recording's three files: *Samples file* (red: the measures kept), *Events
    file* (pink: what the pipeline found, the types the record list has, in `<session>_events.tsv`; the log is always kept, in `<session>_log.jsonl`) and *Camera videos* (teal:
    the frames, with their switch and compression); then *Monitor* (green) and *Remote clients*
    (violet),
    compact boxes in a last
    column, color coded, with **no lines** to them (one per output would be too many): each output
    has a dot of the color of each sink that takes it, and each sink's box says how many outputs
    and events it takes, in its own terms: the samples file its outputs and **columns**, the events
    file its event types, the videos their cameras. Clicking one shows the full list and its
    settings. [D331](../decisions/331-sinks-are-boxes-at-the-end.md), [D321](../decisions/321-a-recordings-files-are-separate-sinks.md)
  - **What a recording keeps** (the profile's `record` list, PLUGINS-SPEC 3.8): the Samples file's card
    has a switch per output it can keep; the red dot on each output is the same switch (filled:
    kept; a ring: could be, isn't; click to change). Only kept outputs get columns in the samples
    file; an output's geometry (the pupil contour) only when the list names it by its ID, and the
    switches write the list as IDs, so once one has been used every output kept is named, its
    geometry too. Frame timing, events, commands, settings changes
    and models are always kept. The dot is only on an output that is a column in every sample:
    models and the rig have none, and hovering one says how a recording keeps it (a model when it
    is fitted, in the session's file as an event; the rig with the recording's settings). Changes
    apply from the next recording and are saved with the
    profile. Adding and removing sinks themselves comes later.
    [D322](../decisions/322-what-a-recording-keeps-is-chosen.md), [D357](../decisions/357-the-samples-files-dot-is-only.md)
  - **The source's card:** which source it is, read only, with its line; no dropdown and no *Source* in the Add row. The source is the
    profile's, chosen with the profile (the start screen's list has one for each kind of source), and its cameras and
    lights are the Rig's (*Open the rig*). Then how the cameras run, the same rows as in the Rig's Cameras card (the mode, or the frame rate and frame size, and for several cameras whether they are *hardware synced* or *free running*, where the source can say), with **Open the rig** for each camera's own settings; then its device's settings (the webcam's camera), and
    each camera's: what it sees, the eye regions and the camera controls (easiest in the Cameras tab); in a card of its
    own, so the rows line up with the text above. A source that lists its devices (the Teledyne
    cameras', through their SDK, [PLUGINS-SPEC 21.2](PLUGINS-SPEC.md#212-what-stays-in-the-core))
    shows the connected ones on demand: **Look for devices**, only while stopped. A simulator's own
    settings other than its camera's are in Settings · Rig, in a folded group *Simulation*, grouped
    as it declares them (Setup, Subject's head, Subject's eye, Look, Image, Light, Custom cameras
    and lights). Files dropped on the window (videos, a recording) are set up here, with **Cancel**. Open rows, as the Settings view's Rig group has them: no
    sections to open, and no search of their own (the Settings view has the search).
    [D428](../decisions/428-the-source-is-not-changed-in.md), [D371](../decisions/371-rig-every-cameras-view-together.md), [D349](../decisions/349-flir-cameras-spinnaker-are-a-source.md)
    Files ([SPEC 16](SPEC.md#16-offline-processing)):
    - *Videos instead of the cameras:* one path per camera of the profile's source, in camera
      order, each labelled with what its camera sees ("Camera 0 · sees the left eye"); **Open**
      plays them in place of the cameras, **Reprocess** runs them from start to end into a new
      session. Both need one video for every camera.
    - *A recording:* its folder (the last recording filled in), *With its own steps and settings*
      (the profile *As recorded*; off, this profile's steps process it), **Open**, **Reprocess**.
    - While a file is open, the card starts with what plays, **Reprocess** (what's open) and
      **Back to the cameras**. The profile's source doesn't change: its box in the diagram is named
      after the file ("Recording demo", "Videos"). [D354](../decisions/354-videos-and-recordings-play-in-place.md)
    - Dropped videos fill the paths in name order, one per camera; a dropped folder fills the
      recording's. A remote window greys both options: files play only on the engine's computer.
  - **A step's card:** its name (the component's, followed by the step's ID when they
    differ, as for a second copy: *(oi.glints.blob-2)*) and what it does; **Component**, a menu when another component of the same
    kind produces some of the same outputs: choosing one puts it in the step's place, and what read
    those outputs keeps reading them (`pipeline.replace`; component IDs only on hover); **Inputs**,
    each with the step it comes from, a menu when more than one step could feed it, and *None* for
    an optional one (`pipeline.connect`); **Read by**, the steps that read its outputs; then its
    settings. Per-eye subject parameters are only named there ("Per eye, in the Eyes tab"). A step
    whose input is missing says so. Below, **About this step**, collapsed at first: open, a box that
    scrolls past a height, with the component's kind (and *What's this?*, its page in Settings · Plugins),,
    what it reads and produces (an output opens its definition) and how it works. Last,
    under a rule, **Remove**, a small button at the card's top right (`pipeline.remove`: what it fed
    connects to another step that produces it, if any).
    [D61](../decisions/061-steps-and-connections-no-slots.md), [D371](../decisions/371-rig-every-cameras-view-together.md)
  - **Three bands, in the order they run.** *Every frame* on top: the source, the
    steps on the images, and each calibration's every-frame step after the eyes (the measures to
    calibrated data with the model in effect; a colored edge, in calibration's color). *Calibration*
    under it, in calibration's color (yellow-green):
    **two boxes per calibration**, its every-frame step in the row above and,
    in this one under it, dashed, what fits that model: **its procedures together in one box** (*Calibrate: 3D eye
    model*, "1 target · a grid of targets" under the title; one procedure: its own name, *Set head
    reference*), started and stopped in the Calibrate tab, with the models it makes among its
    outputs and their state ("fitted 10:42", amber "none yet"); and the models the core gives (the
    rig). *After each sample* at the bottom:
    analysis, on its own thread. Lines that carry the last value (models) are dashed: from a calibration to another step
    that reads its model (the eye model to torsion).
    [D355](../decisions/355-calibration-gets-a-band-of-its.md), [D358](../decisions/358-one-box-per-calibration-in-the.md), [D405](../decisions/405-a-calibrations-every-frame-step-is.md)
  - **What each box runs on**, under its title (PLUGINS-SPEC 19.4): the source, its
    cameras and what they see ("6 cameras, 3 per eye", "1 camera: right eye", "1 camera: face");
    a calibration, which eyes it works for ("each eye", "right eye", "both eyes together", "…, from
    its first image" when an eye has several). An eye step says how many images it runs on each
    frame on its image input, where it belongs: *Eye image × 2*, "× 6, 3 per
    eye", "× 1, right only". A frame-set step runs once per frame and says nothing. Boxes and cards
    carry no step numbers. [D355](../decisions/355-calibration-gets-a-band-of-its.md), [D403](../decisions/403-no-step-numbers-on-boxes.md)
  - **Models in their own color:** their ports, names and lines a gray leaning
    to calibration's violet; a model missing is amber. [D404](../decisions/404-models-have-their-own-color.md)
  - **The rig is no box and has no lines** (PLUGINS-SPEC 8.14): steps read it from the settings. The source's card
    opens Settings · Rig (*Open the rig*), where it's typed in. The screen the
    targets are on has no box either (`rig.screen.*`, in Calibrate; the target display's, later).
    A model the band reads that no box makes (one loaded with a calibration record whose step isn't in
    the profile) gets a box of its own, titled by its definition.
    [D269](../decisions/269-the-rig-on-the-settings-snapshot.md), [D200](../decisions/200-the-cameras-model-the-sources-output.md)
  - **Calibration and analysis components are steps like any other**: they get cards and are added
    like them.
  - **Add** (in the side column, [13.4](#134-adding-to-the-data-pipeline)): one kind
    at a time (*Sources*, *Tracking*, *Calibration*, *Analysis*, *Sinks*), opened by the add
    buttons under the diagram, with a search across the kinds and one line per component: its name,
    its short line, **Add**; what can't be added yet says what it needs first, and opened, which
    step to add. Adding puts the step where what it reads places it (`pipeline.add`) and never
    replaces one: P1 can be added next to the blob finder. Another component in a step's place is
    chosen in its "Component". (*Sources* and *Sinks* list no components yet: a second source and other
    sinks come later, 13.4.) [D375](../decisions/375-settings-for-anyone-profiles-plugins-system.md)
- **Plugins** ([PLUGINS-SPEC 21.5](PLUGINS-SPEC.md#215-the-plugins-tab)), in three columns
  ([D578](../decisions/578-plugin-help-is-the-plugins-tab-no-separate-window.md)): **on the left**
  (240 px) a **search** with a **?** beside it (**About plugins and components**) and how many plugins
  are on, then the **Core** (first under *Shipped with OpenIris 2*, its switch on and disabled: it
  can't be turned off) and every plugin found under *Shipped with OpenIris 2*
  and *Added on this computer*, one line each: its switch and its title (amber when it can't load;
  the line, or the reason, on hover); what is open is marked, a component's plugin too. **In the
  middle**, once a plugin or one of its components is chosen, that plugin's **components** by kind in
  the order frames go through them, each a line with a green dot when in use (its description on
  hover). **On the right** the page of what is chosen, from the top when the choice changes. In a
  window under 900 px wide there is no middle column: the left list is a third of the width and
  the plugin's page carries the components, each with its line.
  - **A plugin's page** (and the core's): its title, ID, on or off, shipped or added, version and
    line; whether it loaded, why not, where it came from, and the steps of the profile that use it. An off plugin isn't loaded, so the components column says *Off on this computer* and names
    what it gives by ID, with where to turn it on; what the catalog doesn't describe yet (sources,
    file readers) is named by ID.
  - **A component's page** (a click on a component, or the Help links of a step): its kind
    (*What's this?* opens the kind's page), the plugin it's from (opens its page), what it does
    (for users), what it **reads** (required or used when present) and **produces**, its settings
    (default, units, per eye, in Eyes, idle only) and, collapsed, how it works (for developers), the
    two levels of PLUGINS-SPEC 10.2. Clicking an output shows its definition (from `docs/outputs/`,
    compiled into the app; *as built,* the engine's, `outputs.describe`,
    [ENGINE-SPEC 5.7](ENGINE-SPEC.md#57-plugins-outputs-source-and-cameras)).
  - **A kind's page** (from the overview or *What's this?*): what it is, its components that are on
    with their plugins, and for developers the interface. The descriptions are
    `component_kinds()` (also in `components.describe`).
  - **The overview** (first, and what opens): what a plugin and a component are, the order a frame
    goes through the kinds (source, whole-frame stages, eye stages, calibration, analysis, then
    the recording, remote clients and the screen), and what each kind is.

  A switch takes effect at once (`plugins.set`) and is kept for this computer. The switches grey
  while tracking, and for a plugin the profile uses (hover names its steps). The data is
  `describe_components()`, also the remote command `components.describe` (*as built,* the app reads
  the command). The pages open from elsewhere through one call: the step's *About this step*
  (*What's this?*, *Its page in Plugins*) and `--plugin-page P` (a component ID, `plugin:<name>`,
  `plugin:core`, `kind:<kind>` or `about`) open Settings at this tab on that page.
  [D316](../decisions/316-a-plugins-help-window-lists-every.md), [D232](../decisions/232-plugins-and-their-components.md)
- **System:** what a recording saves and where (also reachable from the Recording and Camera videos
  boxes in the pipeline), then the engine, profiles folder, remote control and interface: each
  group always open, under a group header, not a section to open, with a
  search above; in two columns when the window is wide enough, as the Settings view
  ([13.2](#132-the-settings-view)). [D371](../decisions/371-rig-every-cameras-view-together.md)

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
│  Glint threshold   [=====| ] │  Glint threshold   [=====| ] │
│  Glint search radius [==|   ]│  Glint search radius [==|   ]│
│  [Copy to left eye]          │  [Copy to right eye]         │
└──────────────────────────────┴──────────────────────────────┘
   (Settings: the ☰ menu opens a separate window)
```

- **A webcam** (a camera that sees the face): each eye's panel shows the level, fixed-scale eye
  image the face stage resampled (it follows the head), with the iris and the eyelid outline its
  steps declare ([8.2](#82-subject-parameters)). The face stage's subject settings (blink ratio,
  minimum score, field of view) are not per eye: they're shown once, below both eyes. (None of
  them declares a preview, so none is a subject parameter: they show in the Advanced drawer, and
  in Settings · Tracking.) In the
  Cameras view a face camera shows each eye's square (not the face step's marks: the Cameras view
  has none); its eyes are found on every frame, so it has no eye regions to drag.
  [D315](../decisions/315-webcams-in-the-interface-head-following.md), [D398](../decisions/398-the-cameras-view-has-no-step.md)
- **One panel per eye some camera sees, as if looking at the subject:** the right eye on the left
  of the screen, the left eye on the right. This is the default; a setting can swap it. A camera
  on one eye only: one panel, the width of the window. No camera on either eye: both panels, each
  saying so. [D301](../decisions/301-the-eyes-are-shown-as-if.md)
- **Each panel shows the eye's region,** whatever camera it comes from: with one camera per eye,
  its frame (or the region set in it); with one camera seeing both eyes, the half that shows that
  eye. Fixed to the region: no zoom or pan. An **N** marks the side of the image the nose is on
  ([8.2](#82-subject-parameters)). [D300](../decisions/300-adjust-has-two-views-eyes-and.md)
- **An image of both eyes together** (a webcam network's strip, PLUGINS-SPEC 19.4): one panel,
  *Both eyes*, the whole width, above the eyes' own (alone when no image is one eye's), showing
  where its step cut it in that frame, at most 4 times its pixels.
- **Several cameras on an eye** ([PLUGINS-SPEC 19.4](PLUGINS-SPEC.md#194-cameras-and-views)):
  the panel shows each view's image side by side, labeled with its camera ("Left eye · camera 1"),
  each with what was measured on it, and under each image its own subject parameters, one slider
  per image on each row ([8.1](#81-per-eye-settings)); a parameter's preview shows on the image
  whose slider is in use. **Same for all its cameras** gives the eye's other cameras the first
  one's; **Copy to the other eye** copies camera by camera. [D65](../decisions/065-subject-parameters-are-each-views-own.md)
- **The eye's subject parameters sit under its image** ([5.3](#53-subject-parameters)). The tab's actions (*Auto threshold*) are on
  the tabs' row; under the eyes, what the images draw (*Overlays*), copying one eye's parameters to the other and *Edit data
  pipeline*. The rest is the Advanced drawer ([5.3](#53-subject-parameters), [3](#3-screens)).
- Each eye keeps its color everywhere: **left eye blue, right eye orange** (labels, traces,
  controls).

### 5.2 Cameras view

Every camera, whole sensor, up to three in a row (six cameras: two rows), each as large as the window leaves room for after the card under it (the card's height, as it was drawn, is what is kept free). The frame appears
where the camera's region of interest (ROI) is on the sensor; the rest of the sensor is dark.
Used for:

- **What each camera sees:** under each camera, a **Sees** dropdown: left eye, right eye, both
  eyes, face, scene, retina, nothing, or a view a component adds (setting `rig.camera<N>.sees`, the profile's: the left eye for camera 0, the right for camera 1, nothing for the others, until the
  profile says otherwise).
  Which camera tracks which eye follows from it. An eye's region is optional: with none set it's
  what the source says, all the camera sends when it sees one eye (whatever its ROI), or half of
  what it sends when it sees both.
  - **A camera that sees one eye** shows no box while the region is automatic: a chip (*Left eye ·
    whole frame*) and **Set region**, which puts a rectangle on the frame to drag and resize. With a
    region set, **Full frame** removes it. A click inside the frame sets nothing.
  - **A camera that sees both eyes** shows each eye's half as a rectangle to drag and resize; the
    first drag fixes both halves.
  - **Dragging fixes only the eyes of the camera dragged.**
  - A region the ROI cuts is said under the camera (*Left eye region is cut by the ROI*; wholly
    outside it: *is outside the ROI: the whole frame is used*), with **Full frame** beside it.

  The region setting is the eye's first view's: an eye's other cameras are outlined in its color,
  the whole image they send.
  [D579](../decisions/579-a-camera-that-sees-one-eye-has-the-whole-frame-until-a-region-is-set-and-a-region-the-roi-cuts-says-so.md), [D344](../decisions/344-each-camera-says-what-it-sees.md), [D269](../decisions/269-the-rig-on-the-settings-snapshot.md)
- **The hardware ROI and the eye regions are different things,** the same with one camera per eye
  or one for both. The ROI is the camera's: what the sensor sends, set once for consistent videos
  and frame rate (or following the eye, [5.6](#56-the-roi-following-the-eye-draft)). An eye region is where the eye steps look within it: to separate the eyes in a
  shared camera, or to leave out a shadow or an eyelash. Regions are drawn on the sensor, so they
  stay where they were drawn when the ROI moves; the core cuts them to what the camera sends, and
  ignores one wholly outside it (the automatic region is used instead); the Cameras view says so when it does ([D579](../decisions/579-a-camera-that-sees-one-eye-has-the-whole-frame-until-a-region-is-set-and-a-region-the-roi-cuts-says-so.md)).
  [D350](../decisions/350-the-hardware-roi-and-the-eye.md)
- **Camera settings:** under each camera's image, one card that reads top down:
  1. The sentence **Camera N sees [left eye] [directly] with up pointing [↑ 0°]**: what it sees (above), how
     (a drop-down of the words its mirror setting declares, `rig.camera<N>.mirror`: *directly* or *via mirror*,
     PLUGINS-SPEC 8.14), and how it is mounted (a drop-down of the rotation's arrows, an up arrow turned by 0, 90, 180
     or 270°, `rig.camera<N>.rotation`). A setting joins the sentence by declaring it: a Bool with `words`
     (its false word, its true word) and a choice of turns, with `lead`, the words that lead into it
     (*with up pointing*); each follows on the same line, or on the next when it does not fit. In a table a Bool with
     `words` is the same drop-down, not a check box, and a choice of turns is buttons side by side.
  2. The frame size and the rate the camera reaches (*320 × 240 of 640 × 480 · 30 Hz*), and a Teledyne (FLIR) camera's
     input line 0, high or low at the end of the exposure, to check a sync signal
     ([hardware.md](../hardware.md#synchronizing-with-other-hardware)).
  3. One table with **one column of labels** (the same width for every row, so the controls line up): **Move ROI**,
     then the **number** (the gain) with its units in it; the exposure is the Rig's only ([D585](../decisions/585-the-rig-sets-how-the-cameras-run-modes-frame-size-rate-exposure-gain-and-which-previews.md)). The rows are not a list typed
     by hand: every setting the engine declares `with_image` shows here (the gain from the source, the
     mounting from the rig), as a setting with a `preview` shows beside the eye in Eyes. The mounting turns and flips
     the frames before anything sees them (PLUGINS-SPEC 8.14). 
  4. Last, pinned to the bottom of the camera's row, **Eye region**, with one line saying what it is: where the eye is looked for; it does not change the
     recorded video, only what is analyzed (*Set region* / *Full frame*, and what the ROI takes away of it,
     [D579](../decisions/579-a-camera-that-sees-one-eye-has-the-whole-frame-until-a-region-is-set-and-a-region-the-roi-cuts-says-so.md)).
  The ROI is **not dragged** (what lies outside it can't be seen, so dragging it would be blind) and **its size is not
  set here**: that is the Rig's (each camera's card there has the source's ROI row: its numbers, typed). The card has **arrow buttons** that move it by a chosen step (8, 32 or 128 px, the
  sensor's pixels), watching the live image. The picture shows the sensor as the pipeline sees it, so for a camera
  behind a mirror the sensor is flipped back, the arrows move the box as it is drawn, and the setting, which is the
  camera's own, gets the rectangle turned back through the mounting.
  **Center eyes** is one button for the whole tab, at its top: it moves every camera's ROI so its eye is in the middle
  of it (command `camera.center_roi` without `camera`; with one it moves that camera's). It is shown only while some
  camera's ROI is smaller than its sensor. The eye is found with `find_pupil` (pupil.hpp), which takes the pupil's level
  from the picture: it never reads the pupil step's *Threshold*, so it does not depend on what the tracking was set to,
  nor on the camera's gain, exposure or lights having changed since. It tries the pupil at about forty gray levels, from the
  darkest in the picture to the one that makes 60 % of it dark, and the pupil is the biggest compact dark blob that holds
  over a range of levels (its highest over its lowest at least 1.3): between a tenth and a half of the picture's width, round
  (a lash, the lid's crease and a shadow are not), and not around another such
  blob (a lid over half the iris leaves the iris's half and the pupil in it: the pupil is the inner one). Every number
  in it is a ratio or a share of the picture, never a gray level and never a size in millimetres, so the same picture twice as bright gives the same
  eye, and it needs neither the rig's scale nor the eye model's iris: the first time a system is used it has neither yet, and Center
  eyes comes first (then the iris is estimated, then the eyes are calibrated). It looks in three places, in this order, and the first that shows the eye is used: **(1)** the frame the
  pipeline has, if the eye is in it and not cut by its edge (no gap in the stream, the cheapest); **(2)** a frame of
  the whole sensor, taken by the source (`FrameSource::grab_full_frame`; the Teledyne cameras take it in tiles by
  moving their window while the stream goes on, [D583](../decisions/583-center-eyes-finds-the-pupil-without-the-tracking-threshold.md)); **(3)** where the last tracked
  pupil was. The answer says which (`from`: *ROI frame*, *full-sensor frame*, *last sample*) and, when the picture
  gave it, the gray level (`level`); the places it looked in before that one come with the reason each gave nothing (`missed`); the notice says
  where it found the eye for every camera it centered, and for one it could not it gives the reason of each place it looked in (*the pupil reaches the edge of the ROI*, *a dark round shape appears but changes
  with the level*, *the source can't take one*, the camera's own words when it failed). A camera that shows no single eye (a face, a scene,
  both eyes at once) or whose ROI can't move is left out without a word; one it could not center (rotated, no eye
  found) is named in the notice, and the others are centered all the same. Where it stops: a picture whose pupil is
  no more than 1.3 times darker than its iris (a very dark iris; or a gain so high that the iris is clipped at the
  sensor's top gray level while the pupil is far from it: about 18 dB over the rendered eyes' default exposure) has no range to hold, and nothing is centered: the reason says so, and the ROI is not moved. A pupil narrower than a tenth of the picture or wider than half of it is not found; and with sizes taken from the picture, an iris that has no darker pupil in it and fills less than half of the picture's width can be taken for the pupil (its center is the pupil's, but its level is not).
  The same finder, with no setting, is what a one-time *measure from the picture* of the pupil's thresholds would use (issue #77).
  A rotated camera has no arrows: its ROI is in the sensor's own axes, so it can't be
  moved here, and a note says so. Smaller frames let the camera go faster. The synthetic cameras simulate all three (brightness scales
  with exposure × gain and saturates; gain amplifies noise; the frame period is never shorter
  than the longest exposure), so this works before real cameras exist. Every camera source names
  these settings the same way, because the core declares them (PLUGINS-SPEC 8.15, standard settings):
  under the source's address (`source.<its ID without oi>.`, PLUGINS-SPEC 25.4: `source.cameras.webcam.`,
  `source.spinnaker.cameras.`), `camera<N>.device`, `.roi.x|y|width|height`, `.size.width|height`, `.exposure` (ms) and
  `.gain` (dB), and `frame_rate`; a source offers the ones its cameras have, with its own
  limits, and the app finds them by `ParamDesc::standard`, not by their paths.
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
  [D345](../decisions/345-the-hardware-roi-is-set-by.md), [D312](../decisions/312-the-cameras-view-shows-each-sensor.md), [D296](../decisions/296-step-0-of-8-15-built.md), [D349](../decisions/349-flir-cameras-spinnaker-are-a-source.md), [D424](../decisions/424-camera-mounting-rotation-and-what-shows.md), [D582](../decisions/582-the-camera-card-reads-as-a-sentence-and-one-table-center-eyes-is-one-button.md), [D583](../decisions/583-center-eyes-finds-the-pupil-without-the-tracking-threshold.md), [D585](../decisions/585-the-rig-sets-how-the-cameras-run-modes-frame-size-rate-exposure-gain-and-which-previews.md), [D368](../decisions/368-no-search-for-a-lost-eye.md)
- **What the steps found, on each camera:** the marks the steps declare
  ([8.2](#82-subject-parameters)), drawn on the whole sensor: the frame's (a face, on the camera
  it names), and each view's on its camera (the pupil, the glints, the iris), with the square a
  step cut a view from (a webcam's eyes) in the eye's color. What isn't found ("No face") is said
  in the camera's corner; an eye's ("Pupil not found") only on its own image in the Eyes view. The
  **N** of the nose is on each image too ([8.2](#82-subject-parameters)).
  [D11](../decisions/011-each-plugin-provides-an-overlay-as.md), [D398](../decisions/398-the-cameras-view-has-no-step.md)
- **Cameras that don't show an eye:** scene cameras, retina cameras, face cameras
  ([SPEC 22](SPEC.md#22-doors-kept-open)), shown with their own overlays, if any.
- **Checking the rig:** illumination, head position, framing, all at once.

### 5.3 Subject parameters

Only the parameters that change from subject to subject. Which ones they are is declared by the
steps ([8.2](#82-subject-parameters)): the settings of the steps in use that declare a preview,
something to draw on the eye while they change; nothing else. Profiles don't choose them
([8.3](#83-profiles-choose-the-monitor-panels)). For the current pupil and glint stages:
[D303](../decisions/303-stages-declare-which-parameters-are-subject.md), [D374](../decisions/374-profiles-no-longer-choose-the-adjust.md)

| Parameter | Setting | Why it changes per subject |
|---|---|---|
| Pupil threshold | `pipeline.pupil.threshold` | Iris color, illumination, eyelashes, mascara |
| Glint threshold | `pipeline.glints.threshold` | Corneal reflections vary with tears, glasses, contact lenses |
| Glint search radius, P4 search radius | `pipeline.glints.blob.search_radius`, `pipeline.p4.blob.search_radius` | How far the eye model's prediction may be off: its ring, the crosses at the predicted places and their names (P1, P1.2, P4) are the preview |

How wide the iris looks is the subject's too, but it's found at calibration or set in Calibrate by
hand, not here; its typical width is a constant, not a setting ([12](#12-calibrate); [PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)).

Each step declares its labels too ("Pupil threshold"); the interface doesn't make them from the
paths.

**Auto threshold** is one button at the top of the Eyes tab, in the format of the Cameras tab's Center eyes (a primary button with the eye, a tooltip),
and it does both eyes at once. A setting can declare a command that Auto runs for it (`auto_command`, in the settings' declaration): the interface
shows the button when a subject parameter in use declares one, and runs each command once, which does every eye's (and every view's) setting and
says what it wrote. Two do today. The pupil threshold's, `pupil.measure_threshold`, runs `find_pupil` ([5.2](#52-cameras-view); no size and no
setting but the smoothing is read) on the picture each eye's camera gives now, over the eye's region, and writes the middle (on a logarithmic scale) of
the range of gray levels over which the same pupil is found; the notice gives that range ("Set Pupil threshold, left eye: 54 (the same pupil from 41
to 71); Pupil threshold, right eye: 52 (…)"), and an eye with no pupil in its picture (a blink, a closed eye, a pupil no darker than its iris) is named
with why and keeps its value, the other eye set all the same. The glint threshold's, `glints.reset_threshold`, puts it back to its **default** (the
declared one, 230 today), where a glint, which saturates, is taken and nothing else is (the PI): it reads no picture and searches for no glint.
Neither is followed while tracking: the values stay settings, shown, saved in the profile, the same in a recording and its reprocessing
([#77](https://github.com/ocular-motor-lab/OpenIris2/issues/77), [D588](../decisions/588-an-auto-threshold-button-on-top-of-the-eyes-tab-sets-both-eyes-thresholds-once.md)).

**The Advanced drawer** (the Advanced button at the right end of the tabs' row, closed at first): on the right of the eyes,
every other setting of the tracking steps in use (the whole frame's and the eyes'), step by step as
the Settings view has them ([13.2](#132-the-settings-view)), in one column.
Which settings change from subject to subject isn't always known in advance: this way any of them
can be tried while watching the eyes: the pupil's smoothing and edge tolerance and the glint size are only here, their effect showing in the threshold's tint and the contour. The eyes stay in view while the drawer scrolls by itself.
[D374](../decisions/374-profiles-no-longer-choose-the-adjust.md), [D387](../decisions/387-four-tabs-while-tracking-in-the.md)

The eye region is set in the Cameras view. Future stages bring their own subject parameters: iris
radius and torsion reference for torsion, Purkinje image thresholds for P4, reference frame and
registration settings for retinal imaging ([SPEC 22.4](SPEC.md#224-retinal-images)).

- **Independent per eye, always.** Each eye has its own controls and values. Two buttons beside the Overlays,
  *Copy left to right* and *Copy right to left*, copy all of one eye's subject parameters when they should match. *Edit data pipeline*, at the top of
  the Advanced drawer with a line saying it adds or removes processing steps, opens Settings at the profile's Data pipeline.
  [D302](../decisions/302-subject-parameters-are-independent-per-eye.md)
- **Each control shows its effect while you use it:**
  - thresholds tint the pixels they select (pupil: darker than the threshold; glints: brighter);
  - smoothing shows what the pupil threshold selects on the image smoothed that much;
  - size limits draw the smallest and largest accepted pupil as circles.
- **Reset** each parameter to the profile's value with the small circular arrow at the end of its
  row (shown only when it differs), or right-click; a dot marks values that differ.
  [D341](../decisions/341-every-setting-row-has-a-reset.md)

### 5.4 Changes while recording

Subject parameters **can be changed at any time, also while recording.** Every change is already
logged, and so in the recording, with a timestamp ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)),
so analysis can find and exclude the samples recorded while a value was changing. While recording,
the Cameras and Eyes tabs show a red **Recording** banner as a reminder. A drag is one edit:
its start and its final value are logged (`settings.begin_edit`, `settings.end_edit`), the values
between apply live without a line each; the reminder is a red pill above the tab,
*Recording: changes are logged*.
[D304](../decisions/304-subject-parameters-can-be-changed-while.md)

### 5.5 Settings while tracking

**Settings** in the top bar's ☰ menu ([7](#7-always-visible)) opens the Settings window ([4](#4-setup)) from
any screen or tab, in a window of its own that can be moved and resized, also out of the main window,
so the eyes stay in view. Settings that can change only while idle appear disabled, with the
reason; so do those that can't change while recording (the rig's).
[D305](../decisions/305-the-full-settings-list-opens-in.md), [D319](../decisions/319-settings-is-reachable-from-any-screen.md)

### 5.6 The ROI following the eye (draft)

**Status:** the following is not built. The measure it follows, the eye's center on the sensor, is
worked out inside the slip estimator (`oi.head.slip`, PLUGINS-SPEC 8.12, part 2), its k and scale from
the rig's geometry rather than the typical 1.2. The 3D eye model follows the head with it (parts 2b
and 4): the slip, `oi/head/slip` from `oi.head.slip`, and the status bar's *Head moved N mm*
([7](#7-always-visible)). [D172](../decisions/172-track-slip-first-then-follow-head.md)

**Why:** for high frame rates the ROI is cropped tight around the eye, but the head can
still move a little (a chin rest, a long session). Without following, the ROI stays where it was
set ([5.2](#52-cameras-view)), and an eye that drifts out of it is lost. Following moves the ROI with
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

**The eye's center on the sensor (`oi/eye/center`; the core works it out inside the slip
estimator, `oi.head.slip`, and only a plugin's step gives it as an output):** where the eye's center of
rotation is in the image, in full-sensor px. It moves when the head moves relative to the camera,
not when the eye turns: a head estimate in camera coordinates, in every sample, recorded and sent
like any measure, whether following is on or not.
[D362](../decisions/362-the-roi-follows-a-head-estimate.md), [D293](../decisions/293-one-box-for-the-slip-the.md)

- **From the pupil and the glints:** when the head moves, the pupil and the glints move alike; when
  the eye turns, the glints move only about half as much as the pupil. In the eye model's default
  eye ([PLUGINS-SPEC 8.5](PLUGINS-SPEC.md#85-the-basic-sets)) the cornea's center is 5.7 mm in front
  of the center of rotation and the pupil 10.4 mm, so the center is the glints plus 1.2 times the
  vector from the pupil to the glints: `center = glints + k × (glints − pupil)`, with
  `k = 5.7 / (10.4 − 5.7) ≈ 1.2` (the rig's light and camera move it a little). A calibration that
  produces an eye model fits k for the subject, which measures the subject's cornea, kept in the
  eye model's shape (the value that keeps the center still across its targets; with no target, a
  placement by hand, [PLUGINS-SPEC 8.8.1](PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)) and
  keeps it with the calibration; until one has run, and with other calibrations, k is the typical
  1.2 ([D370](../decisions/370-k-fitted-by-eye-model-calibrations.md)). The glints are their mean, when all the eye's usual glints are found (as many as
  its lights); a sample with one missing has no center, since the mean would jump. A small step
  after the pupil and glint steps, nearly free.
- **From the Purkinje images:** the same idea with P1 and P4, which move together with the head
  and apart when the eye turns. `oi.eye.center` writes `oi/eye/center` itself, since it knows P4.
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
  moves ([D363](../decisions/363-following-uses-a-two-second-median.md)).
- **It keeps the eye where it was framed.** When following starts (switched on, or after Center eye
  or the arrows move the ROI), it notes, over its averaging time, where its estimate is in the ROI
  (its home) and the room left on each side between what matters in the image and the ROI's edges.
  What matters is the pupil's outline and its glints (with P4, P1 and P4). The main case is a camera
  zoomed in so far that the pupil barely fits, so the dead zone comes from that room, not
  from a number: the ROI moves once the estimate has drifted from home by half the room on that
  side ([D364](../decisions/364-following-dead-zone-from-the-framing.md)). A tight framing moves after a few pixels, a loose one rarely. With no room
  (the pupil already touching an edge), following doesn't start, and says why: make the ROI bigger,
  or Center eye.
- **One move, back home:** then the ROI moves once, so that the estimate is back at its home
  (rounded to the camera's own step), and waits at least 1 s before another ([D365](../decisions/365-following-makes-one-move-back-home.md)). Fewest
  moves, and no overshoot.
- **It never moves without the eye.** It moves only while its estimate was there for at least 80% of
  its averaging time. A blink, a squint, or a lost pupil or glint holds it still.
- **Losing the eye:** after 1 s without its estimate, following pauses. The ROI stays where it is,
  the camera's tile and the status bar ([7](#7-always-visible)) say *Following paused: eye lost*, and
  an event goes in the recording. It resumes by itself when the estimate is back in that ROI (the
  head usually comes back), or after Center eye. It doesn't search: with a small ROI nothing says
  which way the eye went ([D366](../decisions/366-lost-eye-pauses-following-and-resumes.md), [D368](../decisions/368-no-search-for-a-lost-eye.md)).
- **A limit on how far it wanders:** if following has moved the ROI more than its own width or
  height from where it started (switched on, or the last Center eye), it pauses and says so: a
  guard against following something that isn't the pupil ([D369](../decisions/369-following-pauses-past-the-roi-size.md)).
- **How it moves:** through the same settings as the arrows and Center eye
  (`<the source's address>camera<N>.roi.x|y`), so every move is logged in the recording like any change
  ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)), besides each frame's own position. Only
  the position moves, never the size: the frame rate and the video's size stay the same.
- **No cost per frame worth measuring:** the center is a few multiplications per sample; following
  puts one point into a buffer per sample and takes a median a few times a second.

**What a source must do:** move the ROI while streaming (`movable_roi`) and report where
each frame really was (`roi_per_frame`). The synthetic and rendered sources do:
they draw each frame with the ROI they report. The Spinnaker source does when the camera sends its
position with each frame, and says so when it opens. A source that only knows where it asked the
ROI to go could label the frames already on their way during a move with the new position, a few
pixels off: following is refused on it.

**Eye regions while following:** 5.2 keeps a drawn region where it was drawn on the sensor when the
ROI moves. While following, that would leave the region behind as the eye moves, so a drawn region
moves with the ROI instead: each frame's region is the drawn one shifted by how far that frame's ROI
has moved since the region was drawn ([D367](../decisions/367-drawn-regions-move-with-the-roi.md)). A shadow or an eyelash moves with the head too.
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

The decisions of this section are in the log: [D363](../decisions/363-following-uses-a-two-second-median.md), [D364](../decisions/364-following-dead-zone-from-the-framing.md), [D365](../decisions/365-following-makes-one-move-back-home.md), [D366](../decisions/366-lost-eye-pauses-following-and-resumes.md), [D367](../decisions/367-drawn-regions-move-with-the-roi.md), [D368](../decisions/368-no-search-for-a-lost-eye.md), [D369](../decisions/369-following-pauses-past-the-roi-size.md), [D370](../decisions/370-k-fitted-by-eye-model-calibrations.md).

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
  (left blue, right orange). [D307](../decisions/307-one-measure-per-trace-panel-panels.md)
- **Each panel has its own key**, small, in its header: a stroke of each line's color and its name (*Left eye*, *Right
  eye*, *Both eyes*; *Head yaw*, *Head pitch*, *Head roll*; an output's numbers by their fields, *Horizontal
  vergence*). Click one to hide or show it: on every panel with a line of that name, so hiding the
  left eye hides it everywhere. An eye's saccades and blinks stay shaded unless all its lines on
  that panel are hidden. The names and whose each line is come from the engine (`monitor.panels`),
  so a panel of any output gets its key the same way. [D394](../decisions/394-a-key-on-each-monitor-panel.md)
- **Colors say whose a line is:** the left eye blue, the right orange (an eye's second number, an
  output's y, lighter), both eyes together white; every other line (the head's angles, a vergence)
  teal, pink and violet in turn, never an eye's color. The accent's lime is for controls, not
  lines.
- **You choose the panels:** add them (*+ Add panel*), and move or remove each from its header
  (up, down, remove). The layout is saved in the profile, so a torsion profile opens with a
  torsion panel.
- **A panel is one number of an output, named from its definition** ([D589](../decisions/589-the-monitors-panels-are-one-signal-each-titled-and-united-from-the-output-definitions.md)):
  its title is the output's field's name (*Eye horizontal*, *Pupil center x*, *Raw torsion*), its units the field's, its tooltip the field's
  help, with no name typed in the Monitor, in the app or the web client: the engine's `monitor.panels` gives them. An eye's numbers are a
  panel each, never grouped: *Eye horizontal*, *Eye vertical*, *Eye false torsion* (the third Fick angle), *Eye torsion* (Listing's) and *Raw torsion* are five panels, the pupil's x and y two; a definition leaves a field out with `"monitor": false` (the face detector, the eyelid outline, the pupil's shape and ellipse, the torsion rings: drawings and details); what
  one frame has once, the head's pose, is one panel (*Head angles*: *Head yaw*, *Head pitch*, *Head roll*). The eye panels add a *Both eyes*
  line (the one place a panel plots a second output, `oi/gaze/conjugate_angles`).
- **Default panels** of a profile with none of its own, chosen once when it is loaded from what its steps produce: *Eye horizontal* and *Eye
  vertical*, in degrees, when eye angles are produced; else the pupil's x and y in image pixels, with a note that a one-point calibration
  is enough to get a rough approximation in degrees. A panel never changes meaning (nothing switches when a calibration appears): an eye-angle panel with no data says
  so in its plot (*A one-point calibration is enough to get a rough approximation in degrees*), and its lines appear in place.
- **The panels offered come from the outputs being produced** ([SPEC 10](SPEC.md#10-measures)): *Add panel* lists them grouped by what is
  measured (the output's family: Pupil, Eye, Head, Torsion…), by their titles. A drawing (a ring, an outline, a vector, a quaternion) has no
  panel. Not built: Glints, Eye opening, saccade and blink shading with a legend.
  [D353](../decisions/353-trace-panels-plot-the-output-they.md), [D143](../decisions/143-separate-torsion-and-raw-torsion-panels.md),
  [D589](../decisions/589-the-monitors-panels-are-one-signal-each-titled-and-united-from-the-output-definitions.md)
- **Plugins can add their own panels** ([SPEC 18](SPEC.md#18-user-interface)), for things a line
  plot doesn't show well (a gaze map, a torsion polar plot). *Not built* (PLUGINS-SPEC 10).
- One **time window** for all panels (2, 5, 10, 20 s), with all panels sharing the time axis,
  labeled once under the bottom panel; that panel is taller by it, so every plot is the same
  height.
- **Pause** ([D592](../decisions/592-the-monitor-can-be-paused-to-scroll-back-and-zoom-in-time.md)): a button in the row of actions, left of
  the window box, freezes every panel together (tracking and recording go on); it reads *Resume* while paused. Paused, dragging a plot
  scrolls back in time, the wheel zooms the time span (the time under the pointer stays), a double click gives the window back; starting
  to drag or scroll a live plot pauses it. 0 on the axis is the newest row when it was paused. The engine keeps 60 s of the live traces
  (`kTraceHistorySeconds`), and the plot asks it for just the span in view, so a short span is at full resolution. *Resume* goes back to
  live at the window set: the zoom and the scroll are not kept. A file playing has it too, in the file's time: 0 is the frame shown when it was
  paused, the plots hold still while the file plays on, and the engine keeps 40 s of the processed frames either side of the one shown, so
  that is as far as the scroll goes. (The web client's Monitor does not draw a file yet.)
- **The lines are drawn in the set's time, never by when rows arrived** (`time` of the traces,
  [ENGINE-SPEC 5.10](ENGINE-SPEC.md#510-history-and-the-rest)): the set time, the mean of the cameras' own times from the source's
  first set ([SPEC 9.5](SPEC.md#95-clocks)), is the real time of a measurement, the same for both eyes; frames arrive in bursts
  when the computer is busy, and a line drawn by arrival is a staircase for a smooth movement on a fast source. 0 is the newest row's
  and the window the seconds before it (a camera that stops freezes the plot, as a pause does a file's); a row with no time is not
  drawn. Saccades and blinks are drawn from their
  events' `time` (start to end), and events from other programs at theirs (the newest sample's time when they came). The web
  client's Monitor draws the same way. [D544](../decisions/544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md)
- **Playing a file, the panels follow the file, not the clock:** 0 is the
  frame shown and the window is the seconds of the file before it. Paused, the plot holds still
  (a setting changed shows on that frame); a seek or the playback bar moves it with the position,
  showing what was processed of that part of the file (played again, the newest): frames more than
  two apart aren't joined by a line, so a part not processed is a gap, and a frame alone between
  gaps (passed while scrolling) is a dot; saccades, blinks and events sit at their frames. The
  engine keeps 40 s of the file either side of the frame shown, whenever processed (four times the
  longest window), so scrolling back over what was played
  shows it at once; ahead of what was played is empty until it plays. Live cameras go by the
  clock, the last 60 s kept. [D397](../decisions/397-the-monitor-follows-a-file-playing.md)
  Each panel scales its own y axis automatically, or to fixed limits set per panel. (*As built:*
  2, 5, 10 or 20 s, the engine keeping 60.)
- **Each panel's y axis:** two small toggles in its header, by its arrows, **Range** and **Zero**. Neither: it fits
  the data. **Range**: the span shown when it was turned on stays, its middle following the
  median of the data in view (a trace that drifts stays in the panel, at the same scale), with
  **+** and **−** beside it to zoom in and out (×1.5). **Zero**: the median of the data in view when it was
  turned on stays (not the midpoint of its extremes, which an outlier drags), the span fitting the data around it. Both: fixed limits. Saved with the
  profile (`monitor.panels` axes), and gone with the panel. [D401](../decisions/401-a-panels-y-axis-range-and.md)
- **Calibrated data.** With a calibration, panels show calibrated gaze in degrees, and raw image
  measures (pupil position in pixels) are never plotted; they're still recorded. Without a
  calibration (today, and while calibrating), panels show image pixels, and the axis says so.
  *Not built:* nothing switches when a calibration exists; gaze has its own panels, which a
  profile or *Add panel* adds. [D347](../decisions/347-with-a-calibration-monitor-shows-calibrated.md)

### 6.2 Events and cameras

- **Events on every panel:** saccades and blinks from the analysis components
  ([SPEC 12.5](SPEC.md#125-analysis-components)) as shaded spans; events sent by other programs (for
  example the stimulus program, through the remote API) as ticks with their text.
  [D306](../decisions/306-monitor-shows-trace-panels-events-on.md)
- **Camera thumbnails** with their overlays (the **N** of the nose too, [8.2](#82-subject-parameters)),
  to glance at, on the left of the traces (the eyes
  first, as in reading), each labelled with what its camera sees (*Left eye*, *Right eye*), in two
  or three columns when one doesn't fit. Clicking one opens Eyes.
  Calibrate shows the same, on its right, after the procedures and the gaze.
  [D394](../decisions/394-a-key-on-each-monitor-panel.md), [D359](../decisions/359-calibrate-shows-the-eyes-small-like.md)
- **The head, under the eye images**, when a step gives the head's pose (`oi/head/orientation` for the head drawn, `oi/head/angles` for the numbers: the setup's
  head step, `oi.head.sensor` from a headset or a face camera, or `oi.head.fixed` in a chin rest). Side by side: the head in 3D turned by its pose (seen from in front, a
  little to its right and above, its left on our right as the eye images; its eyes in their
  colors, its nose; a collar under it that doesn't turn), and its pitch and roll as a dot in a
  bullseye with rings at 10°, 20° and 30° (chin up is up; right ear down is to our left, as the
  head beside it tips; past 30° a hollow dot on the edge); under them, yaw, pitch and roll, and
  above, which step measures it. **Relative to what:** the head in the world
  ([PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), part 3): a
  headset's turn from its heading at rest with its tracking's pitch and roll (gravity's); with a
  face camera or a chin rest, facing the screen squarely
  is zero; its tooltip says so. [D400](../decisions/400-the-head-under-the-monitors-eye.md)
- **No settings, and no event marking, in Monitor.** The interface doesn't add events by hand;
  events come from programs, through the remote API. [D309](../decisions/309-no-event-marking-by-hand-events.md)
- **No data-quality indicator.** What makes data good depends too much on the pipeline, and the
  traces already show where tracking is lost. [D308](../decisions/308-no-data-quality-indicator-in-the.md)

## 7. Always visible

- **Top bar:** the state (Idle, Tracking, Recording, Error), as a pill that, while tracking, is also the **stop** control (a stop
  square in place of its dot; starting is the start screen's **Start**, idle being the start screen); **Calibrate/Stop
  calibrating** (the first calibration's procedure that shows several targets, *Start
  calibration*, greyed with why when it can't run, also while recording); **Record/Stop recording** with the elapsed time; **participant** and **session** boxes (the recording's folder
  is `participant_session_date-time`, empty parts left out; both are saved with it, setting
  `recording.participant`); the live rate and latency; and a **☰ menu**. While tracking, the
  profile and source are shown as plain text (not controls). **As built:** the state also says
  Starting…, Paused, Calibrating and Stopping…; and **Record** carries the disk check
  ([SPEC 15.5](SPEC.md#155-checks-and-warnings), `recording.check`): a red or amber badge with the
  problems on hover, and a chip beside it (*Slow disk*, *N min of disk left*).
  [D340](../decisions/340-the-top-bar-has-participant-and.md), [D411](../decisions/411-calibrate-in-the-toolbar.md)
- **☰ menu**, from every screen and tab: **Settings…** (opens at Active profile, on its Rig,
  [13.1](#131-the-tabs)), **Open recordings folder** (in Finder or Explorer, made first if nothing
  was recorded yet; on the engine's computer only), **Log…**, **Latency test…** ([SPEC 17.2](SPEC.md#172-built-in-latency-test)),
  camera calibration (later), **Details**, **About OpenIris 2…** (the version and exact build with
  its commit, [SPEC 5.1](SPEC.md#51-version-numbers), and an amber warning for a build with
  uncommitted changes; the platform it runs on; the plugins loaded, and those that didn't load,
  with why; the log file; and **Copy**, the build, the platform and the plugins for bug reports).
  Each opens its own window. The window title carries the build too. [D390](../decisions/390-open-recordings-folder-in-the-menu.md), [D348](../decisions/348-about-openiris-2-in-the-menu.md)
- **Quitting with unsaved changes:** closing the window (or Cmd+Q) with changes since the profile
  was loaded or saved asks first: what changed, then **Save "<profile>"** (or, for a built-in
  profile, a name and **Save as new profile**), **Quit without saving**, **Cancel**. The session's
  name and participant don't count as changes. [D327](../decisions/327-quitting-with-changes-not-saved-in.md)
- **Log** (☰ menu): this run's log ([SPEC 19.1](SPEC.md#191-log)): the last 1000 lines, newest
  at the bottom, monospace, following new lines while scrolled to the end; warnings amber, errors
  and crash reports red. A filter box, *Warnings and errors only*, **Copy all** (the lines shown)
  and **Open log folder** (reveals the file in Finder or Explorer). It reads `recent_log_lines`
  four times a second while open, once a second otherwise (for the badge).
  [D335](../decisions/335-a-log-window-shows-this-runs.md)
- **Status bar:** latency (99.9th percentile), dropped frames, processing time, remote clients,
  each with a colored dot; *Details* opens the engine statistics, **how long each step takes** (the *Timing* tab: the frame set's
  time and its share of the cameras' frame period; the live path's parts, which add up to it, with each eye step for each eye
  under *The eyes*; the steps off the live path apart; asked of `pipeline.timing` twice a second while the tab is open,
  [SPEC 17.3](SPEC.md#173-how-long-each-step-takes)), the connections and the event log. When an error
  has been logged since the Log window was last open, a red **Error · see the log** item (the
  error on hover) opens it. The bars stay part of the main window (they never become windows of
  their own when several viewports are on). **As built,** it also shows the source, frames lost
  with their cause, *Live: skipping N %* and *Not recorded: N*; while recording the disk (*Disk: N
  min left*, *Recording falling behind*, *Videos not saved*). Remote clients show only while
  JSON-RPC is open. A remote window's engine is in the band above the top bar ([3](#3-screens)). With the slip step measuring it, *Head moved N mm* (*Cameras slipped N mm* with the eyes'
  cameras fixed to the head): how far the eye that moved
  most has moved since calibration (`oi/head/slip`, [PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head),
  parts 2b and 4), the move and the roll on hover; amber, *calibrate again*, beyond the slip step's
  `range`.
- **Notices** appear briefly in a corner; errors stay longer. No dialogs block the screen while
  tracking. **As built,** one does: when the disk check fails, Record asks first (*Record
  anyway?*). **[open]** Keep that one dialog, or make it a notice and a refusal?

## 8. Changes to the core

The interface needs three things of the core: per-eye settings, previews, and panels in profiles.
All of them are useful remotely too.

### 8.1 Per-eye settings

Subject parameters need one value per eye.

- A setting is declared **per eye** once. It then holds two values, addressed as
  `pipeline.pupil.threshold.left` and `pipeline.pupil.threshold.right` in the interface, profiles,
  the remote API and the logs. [D302](../decisions/302-subject-parameters-are-independent-per-eye.md)
- Setting the bare path (`pipeline.pupil.threshold`) sets both eyes, for a script that doesn't
  need them apart.
- A stage reads the value for the eye it is processing, from the same per-frame snapshot as
  everything else ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)).
- **An eye seen by several cameras:** each of its other cameras' images has its
  own value, `pipeline.pupil.threshold.left_2`, `.left_3`… (numbered among the eye's images, as
  the samples' columns are), made when the step is declared for that image and starting at the
  eye's first image's value. The bare path still sets them all. Any per-eye setting a step
  declares gets them: the steps don't change, each image's copy of a step reads its own.
  [D64](../decisions/064-extra-views-numbered-after-the-eye.md), [D65](../decisions/065-subject-parameters-are-each-views-own.md)
- The eye region (`eyes.<eye>.x` …) is per eye and **dynamic** (it changes while tracking), so it
  can be dragged in the Cameras view; it is one rectangle ([13.3](#133-setting-controls)).

### 8.2 Subject parameters

A setting is a subject parameter when it declares a **preview**: what the interface draws on the
eye's image while the setting is hovered or changed ([5.3](#53-subject-parameters)). That's all it
takes: Eyes is for tuning while watching the eye, so a setting with
something to show there is one, and a setting with nothing to show isn't. A new step
brings its own subject parameters, and their previews, without any change to the interface.
[D374](../decisions/374-profiles-no-longer-choose-the-adjust.md)

**Only while adjusting:** a preview is drawn only while its setting is in use.
What's drawn all the time is the tracking itself, not a setting: what the steps found. Each step
declares its own **overlay**, marks made from its outputs (a spot, a cross, a contour, an ellipse,
an outline, a square, the 3D eye model), drawn in the order the steps run, one over the other; a step may have none
([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)): the pupil's
outline and center, the glints, P1 and P4, labelled; a webcam's iris and eyelids, and its
face; the 3D eye model where it has the eye on each frame, as its parts in 3D, a mark of its own,
the model with its pose, worked out where it's drawn and never data,
in fine lines with no shadow: the globe's outline and a grid fixed in the eye on the white of the
eye, every 15°, which bends as the eye turns and turns with its torsion; the cornea's cap, the same
grid twice as sparse, in dots, each of its lines going on from one of the globe's; the iris's edge
on its own plane behind the limbus, as the cornea shows it, in faint dots where it's hidden; the
pupil's axis from the pupil to the cornea's apex, longer the more the eye turns from the camera; no
center. The pupil's edge is in the logo's lime and its center a red cross (`#E53935`), the iris
marks stay green, the glints and P1 are violet. A pupil contour's unseen angles are small faint
dots, not a line. In the eye
views the marks stay on the image. The marks go wherever an eye's image is drawn: an eye's crop, a Monitor thumbnail, the eye image a
step resampled from a tilted square (the marks follow the square); not the Cameras view, which
shows the frames as the cameras give them, with only the eye regions. What a step didn't find is said by its marks too ("Pupil not found", "Iris not found", "No
face"), not by the interface; a step may say nothing (torsion).
[D11](../decisions/011-each-plugin-provides-an-overlay-as.md), [D372](../decisions/372-a-webcams-iris-eyelids-and-face.md), [D230](../decisions/230-the-eye-model-on-the-image.md),
[D235](../decisions/235-the-eye-models-overlay-is-the.md), [D398](../decisions/398-the-cameras-view-has-no-step.md), [D177](../decisions/177-torsion-draws-only-its-spoke.md),
[D396](../decisions/396-the-pupil-in-the-logos-colors.md), [D395](../decisions/395-a-profile-with-a-step-whose-ui.md)

**Chosen, saved with the profile:** the Eyes view has an *Overlays* button, whose
popup has a check for each step's overlay (the pupil, the glints, the 3D eye model...), to hide what
it draws on the eye images, one more for each layer a step names for some of its marks (the pupil's *fitted shape*,
apart from its outline and center: [D549](../decisions/549-an-overlay-has-layers-each-its-own-check.md)),
and one for each subject parameter's preview, to keep it drawn and not
only while it's adjusted. Both are settings the interface declares, `ui.overlays_hidden` (step IDs, and `<step ID>/<layer>`) and
`ui.previews_pinned` (subject parameters), lists of names, so the profile saves them like `ui.eye_order`.
*Scale* is the first of those checks: a bar 5 mm long at the pupil's distance, as the rig gives the pixel's size,
subtle, at the bottom left of the eye images, the Cameras view's and the Monitor's thumbnails;
left out when the rig doesn't say or the bar wouldn't fit. *Nose side (N)* is the second: an **N**
at the edge of the image the nose lies toward (left or right; top or bottom for a camera on its
side), on the same images as the scale. The nose is the point between the eyes projected through
the camera as the rig has it (pose, lens), on the image as the pipeline sees it (the mirror's flip is undone), so the N says what the *rig* believes: on the
wrong side of the picture, the rig's mirror flag, rotation or the camera's pose disagrees with the images.
Without the rig's word, no N.
[D415](../decisions/415-overlays-chosen-saved-with-the-profile.md), [D416](../decisions/416-scale-bar-on-the-eye-images.md), [D423](../decisions/423-n-marks-the-nose.md)

A preview is one of a few
primitives with parameters, so a stage describes its own preview and the interface draws it
without knowing the stage:

- **Tint** the pixels a gray level selects: *below* it, *above* it (at least as bright), or in a
  *band* of some half-width around it. The level and the width are each this setting or another
  one: the pupil's smoothing tints what `pipeline.pupil.threshold` selects. A
  tint can also name a smoothing setting (a binomial kernel's radius) when its step smooths the
  image before the threshold: the interface smooths the image the same way first, so the tint
  shows what the step sees (the pupil's threshold and smoothing: `pipeline.pupil.blur`, per eye
  and read for the eye shown). [D406](../decisions/406-pupil-smoothing-is-a-subject-parameter.md)
- **Circle:** the setting as a circle's radius, diameter or area. A glint search's radius (P1's, P4's) is the only place the glints' predicted places are drawn: a cross at each, the circle round it, and the glint's name beside it (*P4*; *P1*, or *P1.1*, *P1.2* … by light when the rig has several lights reaching the eye); the overlay of the glints carries only the glints found, and P4's mark has no text.
- **Range:** the smallest and largest circles of a range set by two settings, each a radius,
  diameter or area. The end being changed is bold, the other faint.
- **Zoom:** a window of the image around a place, magnified in the image's bottom right corner (always, so it does not jump about), one pixel a square (nearest, not smoothed), with its place
  boxed on the image. The place is a point output the preview names (P4), else a second one (where P4 should be, on a frame that has none: when the level is
  most wanted); no place, nothing is drawn. The pixels above a level are tinted, the level a number a step gives for the frame (`oi/p4`'s `level`), read from
  the sample, not worked out in the interface, so a level that follows the frame's brightness is drawn as the step used it; the pixels the step leaves out of
  its search are veiled blue, from what the preview names: beyond an
  ellipse an output gives (the pupil's) shrunk by a setting, and within a setting's radius of a point output's first point (P1's), the two settings the step
  searches by; the image is smoothed as the
  step smooths it (the preview's smoothing setting), and the level is printed in the window. The window's size is given in mm at the eye
  (half its side, 0.75 mm for P4), at the rig's scale; its size on the screen, 30 % of the image's shorter side. A tint can't do this
  one's job: its level is a setting, and P4's moves with the frame's mean.
  [D294](../decisions/294-p4-has-its-own-level-relative.md), [D295](../decisions/295-p4-a-resampled-centroid-three-tries.md)

Circles are centered on a point output the preview names (`oi/pupil/center`), and not drawn while
it isn't measured (a circle around a place means nothing elsewhere); one that names none is
centered on the image. Other settings are named by their full path, or a sibling by its last part (`threshold`,
from `pipeline.pupil.blur`); a per-eye one by its base path, read for the eye shown. Each
preview has a color. The component catalog (`components.describe`, the Help) lists every setting's
preview, so a remote client can draw it too, on the eye images it can ask for (`remote.subscribe`
`images`, [remote.md](../remote.md#eye-images)) with the sample of the same frame.

Shorthands name the common ones: *threshold-below*, *threshold-above*, *edge-band* (around the
sibling `threshold`). [D40](../decisions/040-a-settings-preview-is-declared-as.md)

Previews are drawn from settings, and only while one is in use; overlays are drawn from outputs, all
the time ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)). They are the same
kind of drawing, and should share their primitives. (*Not yet:* the app draws them apart.)

### 8.3 Profiles choose the Monitor panels

A profile lists its Monitor panels:

```json
"monitor": { "panels": ["oi/eye/angles:h", "oi/eye/angles:v", "oi/torsion/angle:angle"] }
```

A panel is one number of an output (`oi/eye/angles:h`) or an output's ID ([6.1](#61-trace-panels)). A profile with no list of its own starts with the default ([6.1](#61-trace-panels)).

The Eyes tab's subject parameters are the steps': a profile doesn't add or hide any. A webcam's face
score, blink ratio and field of view, and SAM's runtime, have nothing to show on the eye while they
change, so they aren't subject parameters: they're in the Settings view, and in the
Eyes tab's Advanced drawer. A profile with `"adjust"` is refused, with the reason. A retinal profile's steps bring their own registration parameters (*no retinal steps yet*).
(The refusal is the one place the core still knows the old key; with no backward compatibility,
such a profile could just as well have the key ignored, as other unknown keys are.)
[D374](../decisions/374-profiles-no-longer-choose-the-adjust.md)

## 9. Look and interaction

What the current interface already does, kept as rules:

- Dark theme with one accent color for anything interactive; red only for recording and
  errors; amber for warnings. Colors are never the only signal: each colored dot has text.
  (*As built,* green marks good states too: Tracking, Done, a fitted model; the Data pipeline
  gives calibration (violet) and each sink a color of its own.)
- **The OpenIris logo's colors:** the accent is
  the logo's lime iris (`#D7DF23`), with dark text on it; the grays lean to its warm black
  (`#231F20`) rather than blue. The logo itself, drawn from its SVG's shapes (the eye, the lime
  iris, the pupil, the red tracking cross), is at the left of the top bar, as it's the app's icon.
  The eyes keep their own colors (left blue, right orange), and the head's angles theirs.
  [D393](../decisions/393-the-openiris-logos-look.md)
- Embedded fonts, sharp on high-DPI screens; numbers in a monospace font (*as built,* in tables,
  the event log and the frame counter; slider values are in Roboto).
- **Group headers in lists** ("Built in", "Yours", "Can be added", the kinds of components) look the same
  everywhere: flush left (never indented like an item), small spaced capitals in full-strength
  text, a rule across the rest of the row, space above. Never dim text that reads like an item.
  (*As built,* the Settings view's groups are bars that open and close, 13.2.)
- **Keyboard:** Enter starts tracking (from the start screen; it never stops it: the top bar's pill does), R starts and stops recording, Space pauses
  videos, the arrow keys step one frame. Nothing else: tabs and views switch by clicking, and
  there is no key for events. Space and the arrows do nothing to a file that is being reprocessed,
  or that plays on another computer's engine. **As built:** when no file plays, Space starts
  tracking too, as Enter does; and the arrows move a slider that was just clicked (13.3).
  **[open]** Should Space start tracking? [D310](../decisions/310-no-keyboard-shortcuts-for-tabs-and.md)
- **The playback bar** (under the tabs while a file plays): back, play or pause, forward, the
  position slider and the frame counter. While reprocessing it is a progress bar ("Reprocessing:
  1234 of 5000 frames"), without controls; a remote window shows the same bar, "Playing on the
  engine's computer" (SPEC 16.5, 16.6). **Reprocess** at its right end: the
  whole file again, with the settings and the calibration in effect now, then back to the frame it
  was on, paused ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar));
  greyed while recording. **Every Reprocess asks first** (here, in Setup and in the source's card):
  a dialog says what it will do (frames, steps, calibration, where the new session goes), with
  **Reprocess** and **Cancel**. [D356](../decisions/356-every-reprocess-asks-first-in-a-dialog.md)
- Videos and recording folders can be dropped on the window.
- **Every path field has a folder button** after it that opens the system's dialog to choose a
  folder or a file: the recording and video fields of Play and Process, and any setting declared as
  a folder or a file (`path_kind`, ENGINE-SPEC 5.5), whose dialog shows only the file types it
  declares. Only when the engine runs in this app: an engine elsewhere opens paths on its own
  computer. A Linux build without GTK 3 has no dialog, and no buttons. [D360](../decisions/360-path-fields-get-a-folder-button.md)
- Slow work (loading videos) runs in the background, with a message; the window never freezes.
- Every control has a tooltip: what it does, its units, its default, and its setting path. (*As
  built,* a setting's: its help, units, the profile's value when it differs, and its path; not
  its default.)

## 10. Decisions

This specification states the current design, in the present tense, with no history. The decisions
behind it (when each was taken, by whom, what was considered and not taken, why, what was tried and
measured) are in the [decision log](../decisions/README.md), one small file per decision. A mark
such as `D12` after a rule links to the entry that explains it.

## 11. Open questions

1. **[open]** **Camera arrangement in the Cameras view:** how a profile lays out several cameras (a grid, eye
   cameras first, a scene camera large?). As built: in camera order, up to three per row; no
   profile chooses.
2. **[open]** **Validation:** a procedure that only measures the error on new targets, without fitting; and
   whether a fit is accepted automatically (now) or after looking at it. As built: no validation
   procedure; a fit is in effect as soon as it's made, its quality the left-out error and the
   drift.
3. **[open]** Two more: whether Space starts and stops tracking (9); and the one dialog while
   tracking, *Record anyway?* (7). And 13.2's groups all open at first, "for now".

## 12. Calibrate

A tab of the main window while tracking, between Eyes and Monitor, on the shared layout ([3](#3-screens)). Calibrations
([PLUGINS-SPEC 8](PLUGINS-SPEC.md#8-calibration)) are chosen in Settings · Data pipeline like any
other step; this tab runs them.

```
 Cameras Eyes [Calibrate] Monitor │ [▶ Start calibration] [▶ Drift correction] ▸ Other ways      [▣ Advanced]
┌─────────────────────────────────┬──────────────────────────────────────────────────┬──────────────────────┐
│ Done 10:42: estimated error 0.2°│ Gaze  ● left ● right ● both     left −9°, +1°    │ Start calibration    │
│ On its own targets: …           │ Calibrated 10:42: 444 frames at 10 targets; …    │  Farthest target …   │
├────────────┬────────────┬───────┤        ○ 0.22°*   ○ 0.14°   ○ 0.07°*            │  Targets, passes …   │
│  (left eye)│ (right eye)│       │        ○ 0.19°    ○ 0.09°   ○ 0.12°              │ Drift correction     │
├────────────┴────────────┘       │        ○ 0.09°*   ○ 0.21°   ○ 0.11°*             │  ☐ Also set torsion  │
│ Left · pupil · x 288–369 · y …  │            ●~~~ gaze, with its trail             │ Gaze                 │
│ (the pupil's range, the run)    │                                                  │ Models in effect     │
│ Right · pupil · …               │                                                  │  …                   │
└─────────────────────────────────┴──────────────────────────────────────────────────┴──────────────────────┘
```

- **The actions** on the tabs' row: each procedure that shows targets is a button (*Start calibration*, the one target:
  *Calibrate, 1 target* or *Drift correction*), the calibration it belongs to beside it when there are several, and an arrow, ***Other ways***,
  that opens toward the right the procedures with no targets (*Calibrate by hand*, *From eye movements*, *Calibrate on the reference
  tracker*) as more buttons, and closes again. While a procedure runs the row holds its progress and **Stop** alone ("Target 3 of 9 ·
  collecting · left eye"; with the grid repeated, "Pass 2 of 3 · Target 3 of 28 · …"); on a file the progress is the playback bar's, the one bar, so the row
  says what it is doing in words ("On the file's targets · 13 seen · fitting") beside **Stop**, and the bar moves without an end while the models are fitted. What a procedure does and makes is its button's hover hint,
  not text on the page. [D591](../decisions/591-every-tab-has-actions-on-the-tabs-row-a-main-area-and-an-advanced-drawer.md)
- **The main area**, under the cameras' notice when there is one: **on
  the left the eyes exactly as Monitor draws them** (the same function, the images small with their marks), and **under them, the per-eye
  displays**: each eye's pupil, or what the calibration fits on, in its camera image: its range, the frames of the run (every frame
  since it started, the last 0.3 s as a line, now as a dot; after it, each target's median numbered), with the choice of point when there are
  several; **on the right of the eyes, the gaze on the screen's targets** (the XY display, [below](#gaze-display)), one box with the legend inside it (each key, left, right and both, hides or shows its gaze when clicked, as the Monitor's keys do, kept with the profile as `ui.gaze_hidden`; both eyes' together starts hidden) and only the target screen, dashed, inside that, no position numbers. While a procedure places
  the eye by hand, refines the model or has fixations to type targets for, its view takes the main area in place of the eyes and the gaze.
  Above the display, in a caption row of its own (never drawn over what is beside it): **a verdict for each eye, good, fair or bad**, from
  its largest error, **under 1° good, under 2° fair, more bad**, with *max* and whether it is the estimate's (on frames left out of the
  fit, the larger of the eye's errors at the targets, extrapolated ones too) or the fit's own (each target's median distance), and
  "Calibrated 10:42 · 444 frames at 10 targets". A procedure that did not fit says *Not fitted:* and why in the same row. Under the
  actions there is no text: the notes and the last result are in the drawer, what a disabled button needs is its hover hint.
- **The Advanced drawer** holds everything that is set or kept: each procedure's settings, what it needs that nothing tracks, its last result (the estimate, the fit's own error, a replaced one),  (the targets' options below, and its switch, *Also set the
  torsion reference*), *Show the gaze on the calibration screen*, and **Models in effect** with the estimated-error tables, the head
  model's lines, *Save the calibration…*, *Load a calibration…*, *Clear the calibration*. What a video does to the procedures
  ([On a file](#on-a-file)) is a note at the top of the drawer. Closed at first, remembered by the tab.
- **Cameras** ([PLUGINS-SPEC 8.14](PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
  (d)): Calibrate holds no camera calibration, only what the eye calibration needs said, above the main area. Every camera known by the
  printed dot grid or typed in: nothing. A camera known only by the iris's size (none unknown): one muted line, "Cameras approximated
  by the iris. Improve in Settings, Rig.", because that is less than the dot grid or typed numbers. While a camera isn't
  calibrated: a notice at the top, "The cameras aren't calibrated: nothing that needs them can run.", with two choices.
  **Quick, by the iris** opens a popup over Calibrate (not Settings): the same *By the iris* view as the Rig's tool, each
  camera's image large with a circle about each pupil, *Iris width in the image, px*, and **Apply**, and *Cancel*; the subject
  looks into the camera; Apply closes it and the notice goes. **Set up the cameras…** opens Settings · Rig, where the
  tool is; closing the tool returns here ([4](#4-setup)). Both need tracking, and say so when it isn't started. Forget,
  Recalibrate and the dot grid are the Rig's.
  [D573](../decisions/573-camera-calibration-is-a-tool-of-the-rig-calibrate-keeps-a-notice-and-a-quick-popup.md), [D409](../decisions/409-the-cameras-card-calibrate-by-hand.md)
- **Procedures:** every procedure of the calibrations in use, each a button in the actions with what it makes and
  what it needs in its hover hint; the ones few people need (Calibrate by hand) under **Other ways**. One whose inputs nothing tracks says so ("Needs Head orientation, which nothing in
  this profile tracks. Add Face (MediaPipe) first.") and can't run. **Run** starts it; a progress
  bar shows the target and the phase (settling, collecting) and, when one eye alone sees the target,
  that eye ("Target 3 of 9 · collecting · left eye"; with the grid repeated, "Pass 2 of 3 · Target 3 of 28 · …"), with **Stop**; the result stays
  below it: **the estimate** of the error on frames the calibration was not fitted on, the headline, in degrees per eye and the largest, with how it was made
  ("left out each of the 3 passes in turn…", "left out each target in turn…: 4 targets are outside the others' places, so scored by extrapolation, and it reads high"),
  and under it, in a caption, the fit's own error on its targets; or, when it could not be estimated (one target, a fit that cannot be made without a target), *Not estimated:* and why; or
  why it wasn't fitted ([PLUGINS-SPEC 8.8.6](PLUGINS-SPEC.md#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on)). Nothing is held or refused by the estimate: the models are in effect as the fit ends. A procedure with a switch shows it as a checkbox above
  **Run** ([PLUGINS-SPEC 8.1.1](PLUGINS-SPEC.md#811-calibration-runs)): the 3D eye
  model's one target, *Calibrate, 1 target* while no model is in effect and *Drift correction* once
  one is (below), has **Also set the torsion reference**
  (`calibration.gaze.eye_model.torsion_with_one_target`), checked and greyed while no torsion
  reference is in effect (its tooltip: "On: no Torsion reference is in effect, so this procedure sets
  one."), off by default once one is. Every procedure of the 3D eye model sets the torsion
  reference ([PLUGINS-SPEC 8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)), so there is no
  procedure of its own for it. [D244](../decisions/244-the-torsion-reference-from-the-3d.md), [D209](../decisions/209-which-eye-sees-each-target.md)
- **Models in effect:** each model, where it came from, when, by which procedure, and how good
  (the estimate of the error on frames it was not fitted on and the fit's own error, the drift one target found after a grid, or "an average eye,
  placed by one target"; **Estimated error**, open, under the model that carries it: how it was made, a row per target as shown from between the eyes (each eye's error there, *extrapolated* where it was scored by extrapolation), the rms and the largest, and with passes each pass's, a pass in which something moved standing out; or *Error not estimated:* and why; the same in the web client; for the 3D eye model with a second stage, its error on left-out targets beside the model's
  own, and a warning when it was not applied or adds more than the limit: *the model is wrong here*, PLUGINS-SPEC 8.5.3; under the eye model, **Fitted parameters** (closed, its title saying how many are far from a typical eye): each eye's fitted values beside the typical eye's value and width, the prior the fit started from (*free* for one with none), and how many widths apart they are, 3 or more in yellow and 5 or more in red, to see a parameter the data bent far; **Second stage**, open, per eye whether it is applied (or why not) and a table of each target as that eye sees it, the model's error there, the stage's on the targets it was fitted on and on the one left out (amber where it did worse than the model alone), and what it adds, with the rms of each; the same in the web client); the reset arrow forgets it (its calibrated data stops). The width of the
  typical iris, the one assumed, is a constant of the typical eye, with no setting and no row
  ([PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)).
  Loading a profile starts uncalibrated, unless the profile names a calibration. The models
  in effect and the runs behind them, with their frames, are one calibration record, kept in memory
  (the result says so); *Save the calibration…* writes it (a path, or the system's dialog) and
  *Load a calibration…* puts one back, from a path or the system's dialog (a recording keeps its own,
  `<name>_calibration.json`). One made with other steps opens
  *Other steps*: what differs, with *Use its steps* (only while stopped), *Load anyway* and
  *Cancel* (`calibration.save`, `calibration.check`, `calibration.load`;
  [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)). **Clear the
  calibration** (beside them, PLUGINS-SPEC 8.13) forgets every model in effect at
  once, as each one's reset arrow does for one (`models.reset {}`) and the runs behind them go;
  *Load a calibration…* can put it back, its eye model's iris with it.
  [D268](../decisions/268-the-calibration-record.md), [D147](../decisions/147-iris-set-in-calibrate-not-eyes.md),
  [D248](../decisions/248-no-typical-iris-setting-the-screen.md)
- **One target and the grid:** every gaze calibration has *Start calibration* (the grid) and
  *Drift correction* (one target) ([PLUGINS-SPEC 8.8](PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)).
  **One target is one button with two names:** with no model in effect for that calibration it is
  *Calibrate, 1 target* (a typical eye, or a regression's average map, is placed on the look at the center),
  and with one in effect (a grid's, a placement's, an earlier one target's) it is *Drift correction*. The core
  names it (`calibration.list`'s `name` and `description`; the procedure's id stays `one_point`), so every
  interface shows the same; its result says how far gaze was off and, for the 3D eye model, how far the head
  moved since the calibration (left, up and roll, from the head the calibration found, never from the
  correction before).
  Each procedure is its button, named so (no header line, no *Procedures* heading; the calibration
  it belongs to beside it when there are several), its description in its hover hint, *Start calibration*
  first; the ones with no targets shown (Calibrate by
  hand, From eye movements, Calibrate on the reference tracker) under **Other ways**. Where
  the targets are shown (the screen, its distance and width) is in the Advanced drawer, under the
  procedure that shows several. Its settings: **Farthest target**
  (the procedure's `amplitude_setting`, horizontally), **Aspect ratio** (its `aspect_setting`: the
  top and bottom targets at the farthest over it, 4:3 by default) and **Targets** (its `count_setting`, how many in all:
  3 in a row, 5 in a cross, 9 in a 3 × 3 grid, 13 with the quadrants' middles: the same layouts for
  every calibration, `calibration_targets`; a regression offers only 9 and 13, fewer can't fit its
  map), **Passes of the grid** (its `repeats_setting`: the whole grid again in the same order, 1 to 10, 1 by default;
  the error is then estimated by leaving each pass out, [PLUGINS-SPEC 8.8.6](PLUGINS-SPEC.md#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on)), **Eyes that see the
  targets** (`calibration.target_eyes`, the core's, for every procedure that shows targets: Binocular;
  Monocular, both eyes; Monocular, left or right eye only; [PLUGINS-SPEC 20.4](PLUGINS-SPEC.md#204-which-eye-saw-the-target)), the off-the-screen
  warning and *Fit to the screen* beside them (the procedure's own line says only "Some targets are
  off the screen: see Advanced"), and the screen as the rig has it, with *The screen, in Settings ·
  Rig*. The luminance behind the targets is set there too ([PLUGINS-SPEC 20.4](PLUGINS-SPEC.md#204-which-eye-saw-the-target)):
  **Background luminance** (`calibration.background`, mid-gray by default), **Vary the background**
  (*off*, *sweep* or *steps*; off by default) and, for a varying one, **Background, darkest**,
  **brightest**, **one cycle** (8 s) and **steps in a cycle**. The target window's background is that
  level, changing while it varies, and the bullseye and the words take the contrasting color (black
  on a bright background). The result says when the background varied and an eye's pupil covered
  under 1 mm. [D410](../decisions/410-start-calibration-and-drift-correction-procedure.md), [D275](../decisions/275-one-target-has-two-names-by-state.md),
  [D248](../decisions/248-no-typical-iris-setting-the-screen.md), [D413](../decisions/413-targets-counted-typed-in-opens-the.md),
  [D414](../decisions/414-the-targets-aspect-ratio.md), [D209](../decisions/209-which-eye-sees-each-target.md),
  [D283](../decisions/283-the-luminance-behind-the-calibrations-targets.md)
- **The head model says how far the head has moved** ([PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references)):
  under the head model in *Models in effect*, when and by which procedure the head was calibrated
  ("Calibrated 14:31:30 · oi.gaze.eye_model: Start calibration"), then "The head is where it was calibrated" or, after a
  correction, "Corrected 14:32:21: the head moved 1.5 mm left, 0.3 mm down, 0.4 mm forward, roll +0.5° since the
  calibration" (always from the calibration's head, never from the correction before), and **Corrections (N)**, closed:
  each one's time, its move since the calibration and how closely the slip step had predicted it. The lines come
  from the head model's `at_calibration` and `corrections`. [D426](../decisions/426-the-head-models-lines-in-models.md)
- **A result says when its models were replaced:** the last result's line stays only as long as the
  models it made are in effect; once something replaces them (a profile's calibration, a file
  loaded, a clear, another run) it's dimmed and says so: "No longer in effect: replaced by
  JorgeOneTarget.json" (`calibration.status`'s `result.replaced`).
  [D248](../decisions/248-no-typical-iris-setting-the-screen.md)
- <a id="gaze-display"></a>**The gaze field shows the targets and where the eyes are, one view:** each eye's gaze now (a
  dot with a short trail) and, after a calibration with targets, every frame it collected, at its
  target, where its fit puts each eye's gaze (small dots in the eye's color; none averaged), with
  each eye's median distance from their targets ("Calibrated 19:29:55, as its fit puts them: 412
  frames at 9 targets; from their targets, at the median, left 0.31°, right 0.27°"). In degrees
  (Fick angles from between the eyes, as the targets are), the screen outlined dashed. Hidden while
  a procedure runs and once the result's models are replaced. After a calibration, the estimated error is written beside each target (the larger eye's, in degrees; a star
  where it was scored by extrapolation; the places are the estimate's own), not while a procedure runs. The points come from
  `calibration.points`, fetched once a result (the status is fetched every poll). A
  procedure that needs another first (the webcam network's one target needs a grid) greys *Run*
  and says why. [D412](../decisions/412-the-gaze-field-one-view.md)
- **By hand** ([PLUGINS-SPEC 8.8.1](PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)):
  *Calibrate by hand*, the third procedure of the *3D eye model* (`oi.gaze.eye_model`,
  beside *Drift correction* and *Start calibration*), an
  alternative to the 9 targets, has no target. Its *Run* holds the frame
  shown (its row says "Placing by hand on frame N") and shows each eye's image large in place of the
  gaze field, the eye model drawn on it as the live overlay draws it (the engine's
  `calibration.preview`, drawn with the component's own marks): the globe's outline and grid, the
  cornea's cap in dots, the iris's edge (the limbus), its center a +; with an o at the cornea's center
  to slide it along the pupil's axis, the pupil, the glints; and a circle about the pupil's center,
  how wide the iris looks: as
  wide as found on the frame, the iris's edge found drawn as dots, or as the eye model in effect has
  it; not known, faint, as wide as the iris the eye model draws. Its edge drags it (white while held);
  it stays on the pupil, so with the eye looking away it sits off the iris, a frame where the eye faces
  the camera best. Dragging the + (or anywhere) moves the
  globe, its outline sizes it (white while held; the width dragged sets the globe's radius); the wheel
  zooms, the arrow keys move it a pixel (with Shift, a fifth). Under each image its
  numbers, typed in too (the globe's center, *Globe's width in the image, px* (what its outline
  drags; typed, it sets the globe's radius the same way: the cornea's center follows, the iris's
  width in the image and the eye's distance stay as they are, and its tooltip says so), *Iris width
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
  them: *The subject looks at the zero position on this frame* and *Follow the video* (the same model
  on the frames coming in, turned by each frame's pupil). *Apply*, *Another frame* and *Cancel* are the tab's actions on the
  tabs' row, in place of the buttons and the progress, beside "Placing by hand on frame N".
  Live and on a file alike; no target window opens. [D146](../decisions/146-calibrate-by-hand-as-third-procedure.md),
  [D407](../decisions/407-calibrate-by-hand-draws-the-eye.md), [D245](../decisions/245-the-iris-as-it-looks-in.md),
  [D239](../decisions/239-iris-circle-stays-on-the-pupil.md), [D408](../decisions/408-the-globes-size-typed-as-its.md),
  [D286](../decisions/286-calibrate-by-hand-the-globes-size.md), [D237](../decisions/237-shape-and-kappa-not-set-by-hand.md)
- **From eye movements** ([PLUGINS-SPEC 8.8.4](PLUGINS-SPEC.md#884-the-eye-model-fitted-from-eye-movements-by-the-iris)):
  the 3D eye model's fourth procedure, for videos with no calibration in them: no
  targets, nothing asked of the subject, the frames as they come, live or a file playing. Its *Run*
  starts it (its row says "Refining as the frames come", and the phase) and, in place of the gaze
  field, shows each eye on the latest frame kept with the eye model so far drawn as the live overlay
  draws it (`calibration.refining`, the component's own marks), under it the globe's center and
  pixel size, the frames kept, how far the eye turned and, once it has checked, how well the globe is
  known, and the score round by round (a plot); above, how it stands (how far the eyes have turned
  against what they need, how far the globes moved lately) and a bar. *Use it now* ends it with what it has, *Cancel* fits nothing. Its model's line in *Models in
  effect* says "placed by the iris", with how well each globe is known.
  [D242](../decisions/242-from-eye-movements-a-procedure.md)
- <a id="on-a-file"></a>**On a file** (videos or a recording in place of the cameras): no target is shown, and the tab
  says how each procedure runs: one target takes the next frame; more ask where the file's targets
  were (below), their **Start** reading *Start calibration…* (no dots when the file gives its own targets). One target over a stretch of the file (SPEC
  16.9) runs through the commands; its row and the playback bar show how far, and a notice the
  result. A recording's models
  are in effect as recorded, changing at the frames they changed (SPEC 16.2). *Drift correction*
  runs any time on a file, playing or paused, and takes the next frame as the subject looking at the
  center; no target window opens over a file. *Calibrate on the reference tracker* runs on a file
  that gives another tracker's gaze ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)): its
  progress is "Through the file", the playback bar says "Calibrating on the reference tracker: 208
  of 613 frames", and a notice gives the result when it ends, with "Reprocess to apply it to every
  frame". [D361](../decisions/361-reference-tracker-calibration-runs-on-files.md)
- **Where were this file's targets?** ([PLUGINS-SPEC 8.8.3](PLUGINS-SPEC.md#883-n-targets-on-a-file),
  [D608](../decisions/608-a-grid-on-a-file-asks-where-its-targets-were-a-targets-file-is-one-answer.md)):
  *Start calibration…* of a grid on a file, unless the file gives its own targets (`oi/target`: it
  just starts). The question stands under the button with **Load targets file…** (the system's
  dialog for a `.tsv`; the file's rows are checked first and a refusal says what is wrong and
  where), **I don't have it** and **Cancel**. A targets file runs through the whole file: the row
  says "On the file's targets · 11 seen", the playback bar "Calibrating on the file's targets:
  frame N of M", the gaze field draws the file's own targets (not the grid's) and lights the one
  in force on the frame being processed (and after the run, with the errors beside them, the
  targets it fitted), and when it ends a notice gives the result ("Calibrated on the targets of
  x.tsv: …. Reprocess to apply it to every frame") and the file plays again, paused where it was
  when the person started.
- **On the subject's fixations** (*I don't have it*, [PLUGINS-SPEC 8.8.3](PLUGINS-SPEC.md#883-n-targets-on-a-file)):
  runs a stretch of the file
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
  [D194](../decisions/194-n-targets-on-a-files-fixations.md)
- **Targets that don't fit:** the tab says how far the target screen reaches at the viewing
  distance (a laptop at 60 cm: about ±14° × ±9°). A procedure whose targets go beyond it says so,
  and the gaze grid offers **Fit to the screen**; the gaze field outlines the screen. Targets are
  Fick angles ([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-who-shows-them)), so the screen
  reaches less far up and down toward its sides: the reach given is across its middle, a target is
  off the screen when its own point is, *Fit to the screen* offers the largest grid whose every
  target shows, and the outline's top and bottom curve in toward the corners. A target
  that's still off the screen is never a silently empty screen: the target window says where it
  would be. While a procedure runs, keys other than Esc do nothing (Space doesn't stop
  tracking under the subject). [D334](../decisions/334-calibration-targets-must-fit-the-target.md)
- **Targets are shown on** the screen of the rig (Settings · Rig, *Screen*, which the drawer's settings read and
  open), to place targets in degrees, in three cases. **A local display:** the display to choose (0:
  a second display if there is one), the viewing distance and the display's width (0: as the display
  reports it), and under them the display's resolution, its size and where the size comes from,
  with **Identify displays**, which flashes each display's number on it, the targets' marked.
  **A source that draws the targets itself** (a headset): no display and no resolution, but still
  the distance and the width. **A remote display:** to come (a connected client would serve as the
  display: an error and a reminder to connect one if none is, and an API to list the displays, their
  resolutions, and flash their numbers). The display choice is also in Settings · System (*Display
  for the targets*). A
  stimulus program can show them itself: it starts the run with `shown_by` `program` and draws what the
  events say, and the app then draws no target window for that run, only the progress and the result
  ([ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)). *Not built:* a remote
  display; the screens offered are the app's own computer's, and an app connected to
  an engine elsewhere draws the targets on its own screen.
  [D41](../decisions/041-calibration-targets-are-shown-in-one.md),
  [D421](../decisions/421-rig-and-eyes-details.md), [D563](../decisions/563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md)
  **Show the gaze on the calibration screen** (in the Advanced drawer, off at start): a dot where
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
- **The eyes:** each camera's image, small, with what was found on it, as Monitor draws them: to see the
  pupil is still found while the subject looks at the targets. In two or three columns when one
  doesn't fit (three cameras per eye). Clicking one opens Eyes. They are on the left of the main area, the per-eye displays under them.
- **The target window:** full screen, at the calibration's background luminance (mid-gray unless
  set otherwise), a white disk that shrinks while the eye gets there and holds while samples are
  collected, with a black center (on a bright background, a black disk with a white center); Esc
  stops.
- **Monitor** can show calibrated gaze (Eye horizontal and vertical, each eye and both together, in the head). Showing only
  calibrated data once calibrated is not done yet ([6.1](#61-trace-panels)).
  [D347](../decisions/347-with-a-calibration-monitor-shows-calibrated.md)

## 13. Settings for anyone

### 13.1 The tabs

**Profiles · Active profile · Plugins · System.** The profiles to choose from are one tab and the profile in use another; what belongs to
this computer, whatever the profile, is in the last two. The second tab's label is always *Active profile*, never the profile's name (names are long). [D392](../decisions/392-settings-profile-plugins-system.md),
[D386](../decisions/386-the-plugins-tab-goes-second.md), [D375](../decisions/375-settings-for-anyone-profiles-plugins-system.md)

- **Profiles:** the library, as described in [4](#4-setup): a searchable list of every profile on the left and the selected one's page on the
  right, with New, Copy, Export…, Load… and Delete…, and a radio button on each row for the profile in use.
- **Active profile:** on its first line the profile's whole name (wrapping), how many changes aren't saved in it, and **Save** (yours only: a built-in profile stays as it is) and **Save as…**
  beside it, which act on what is being edited. The start screen keeps its list; this tab has none. Then four **views** of it, side by side in this order: **Rig** (the
  cameras' places and lenses, the lights and the screen, drawn in 3D, [4](#4-setup)), **Eye model**
  (below) and **Data pipeline** (how things fit together: the steps are added, removed and set
  there), then **Details** (its name and description, [4](#4-setup)). There is
  no view of every setting at once: every setting is in a step of the Data pipeline, in the Rig, in
  the Eye model or in System. In the Data pipeline the add buttons are above the diagram, and with
  no box clicked the right panel shows every step's settings, in the order the steps run; a click
  on a box shows that step's card alone. [D420](../decisions/420-the-settings-view-is-gone-the.md)
- **Plugins** and **System:** this computer's. System starts with **Debug** (debug mode,
  [14](#14-debug)).

**The Eye model view** ([PLUGINS-SPEC 8.5.4](PLUGINS-SPEC.md#854-the-eye-population)) is where the
kind of eye the subject has is chosen and read. **Kind of eye** is a menu of the database that
ships with OpenIris 2 (`populations/eye-models.json`; one flat list), its description under it. On
the left, the eye drawn and, under it, both eyes of the kind rendered; on the right, its numbers,
each with its typical value and, beside it, ± how far a calibration may move it. They are in
millimeters, degrees and the reach ratio, never as the fractions of the eye's size they are kept as.
[D418](../decisions/418-settings-eye-model.md)

- **One size:** *Globe's radius, R* (the sclera's sphere about B, without the cornea) is the one
  size: typing it scales the whole eye, every part with it (the headers say *all follow R*). Nothing
  else changes R: the cornea's radius and the iris's width move the cornea's center and leave R. The
  cornea's center, C1, is derived: its row is dim, its spread still typed. The view's intro and the
  rows' help say so. [D274](../decisions/274-r-changes-only-when-r-is.md)
- **The numbers:** the iris's width, the cornea's radius, the pupil's place behind the limbus's
  plane, the distance between the eyes, the pupil's smallest and largest, the lens (its depth
  behind the apex, its thickness, the radii of its two surfaces, its two indices), kappa (horizontal
  and vertical) and the reach up and down over aside. A dim block, *Follows from the above*, shows
  what follows (the limbus's plane, the pupil's distance from B, the apex, C4 from C1).
- **A change** makes "*kind* (edited)", a copy kept whole in the profile
  (`subject.population_edited`), with **Reset to** *kind*. A number the entry would refuse (a lens
  radius under the largest pupil's) is not taken: the eye stays as it was and the view says why.
  *Not built:* **Save as…** a new kind in the user's folder, and the kinds in lists by species.
- **The drawing** is the eye in section, to scale. Its scale holds while a number is dragged (it
  follows the radius of the kind the numbers started from), so only the part that changes moves.
  It names its parts (B and A, the centers the eye turns about up and down and aside; C1, the
  apex, the limbus, the pupil; the lens, with its two surfaces; C4, the center of the lens's back
  surface; the fovea) and draws the sclera's sphere about B through the limbus as the globe, the
  **visual axis** from the fovea through the pupil beside the **optical axis** (the pupil's axis),
  both labelled; there is no circle for R as half the axial length. Hovering or dragging a number
  lights its part and draws its size as a dimension line. [D419](../decisions/419-eye-model-what-depends-on-what.md)
- **The render** under the drawing shows both eyes of the kind from the front (the subject's left
  on the right), looking at infinity, with a light just below the camera; it is drawn again in the
  background when a number changes, as wide as the column lets it and no taller than a third of the
  tab. [D272](../decisions/272-the-portrait-the-eye-model-tab.md)

**Settings opens at Active profile, on its Rig** from the ☰ menu, every time; it does not reopen
at the tab last used ([7](#7-always-visible)). What opens Settings for a reason opens its view: the
Rig box, the Recording box (System), Edit on the start screen (the Rig; a step whose component isn't
here, that step's box in the Data pipeline), New and Copy (the Data pipeline), all in Active profile. [D376](../decisions/376-settings-opens-at-profiles-every-time.md), [D421](../decisions/421-rig-and-eyes-details.md)

### 13.2 The Settings view

The Settings view: every setting of the profile in use.

Every setting of what's in use (the rule of [4](#4-setup): the source in use, its cameras, the
steps in use), one row each, organized by what a person wants to change rather than by how the
pipeline is built. Each setting appears in one place only.

```
[ Search settings…                                ]   12 match    ○ Changed only

THIS SUBJECT                  Right eye                  Left eye
  Pupil threshold             − ━━━●━━━━ +  58           − ━━━●━━━━ +  60        ↺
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
      Place (x y z, mm)          380   −31.5   0
      Angles (yaw pitch roll, deg)   180   0   0
      Aim          [ Custom angle ▾ ]
      …
  Camera 1 · sees the left eye · sensor 640 × 480  …
  Eyes and lights
    Light 1                                              ×
      Place (x y z, mm)        40   14   24
      Angles (yaw pitch, deg)  165  −20
      Aim          [ At the left eye ▾ ]
      Beam         37 deg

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
  in its color, with *Copy right eye to left* and *Copy left eye to right*. A face step's
  settings, which aren't per eye, span both, as in 5.1 (none now: every setting with a preview is
  per eye, 8.2).
- **Rig,** one group, as Settings, Rig has it: the source's own settings first, under its name;
  then a block per camera, titled with what it sees and its sensor: what it sees
  (`rig.camera<N>.sees`), the region of each eye it sees (`eyes.<eye>.*`), and the source's settings
  for that camera (`<the source's address>camera<N>.*`, the naming every camera source uses,
  [5.2](#52-cameras-view)). Last in the block, **Place and lens:** the camera's rig numbers
  (`rig.camera<N>.*`: what it's fixed to, the mirror, its place, the lens), as in its card in Rig.
  Then **Lights** (the lights and what they're fixed to, `rig.lights` (how many) and `rig.light<N>.*` (each with its place, yaw, pitch and beam), `rig.lights_fixed_to`; where
  the eyes are is the head model's, PLUGINS-SPEC 8.14) and the **Screen** the calibration targets
  are shown on (`rig.screen.*`). [D377](../decisions/377-a-cameras-rig-numbers-in-its-block.md), [D374](../decisions/374-profiles-no-longer-choose-the-adjust.md)
- **Calibration:** each calibration step in use, with its short line
  ([13.4](#134-adding-to-the-data-pipeline)). A step's settings in a folder of their own, two or
  more, are a block under the step's, indented like *Place
  and lens*, titled after the folder (*Prior*) with the phrase the step gives it
  (`setting_folder(folder, note)`, the catalog's `setting_folders`): how far the fit may move each from
  where it starts, so the numbers aren't taken for the eye's own. The same in the step's card in Data
  pipeline. Any step's, by the one rule; a lone setting in a folder stays among the step's.
  [D417](../decisions/417-the-eye-models-priors-apart.md)
- **Tracking steps** and **Analysis steps,** apart: the steps on the whole frame and on the
  eyes, then those after each sample, each in the order they run: its name as in its box, its short
  line, and **Show in Data pipeline** (that tab, with the box selected); then its settings, the same
  rows as in its card, without those in This subject.
- **Other,** at the very end, only when there is something: any setting of what's in
  use that none of the groups above holds, by its section, so a search always finds it.
- **Not the System tab's** (recording, engine, profiles folder, remote control, interface): it has
  its own tab.

This subject shows each eye's first camera; an eye seen by several cameras has its others' values
in the Eyes tab, under each image ([5.1](#51-eyes-view)).

**All open at first** (for now; **[open]**, 11): every group shows its rows when the tab opens;
clicking a group's header closes it. If the tab turns out too long, the parts mostly for experts
(each step, each camera's Place and lens, Rig, System) are the ones to start closed. [D378](../decisions/378-settings-view-opens-with-groups-open.md)

**Search,** ready to type when the tab opens: every word must appear (as in Profiles' search), in a
setting's label, its help, its path, or the name of its group or step. While searching, groups with
a match open and the rest hide, with how many match; nothing found says so, and that only the
settings of what's in use are listed. Clearing the search shows the groups as they were.

**Changed only:** only the rows with the dot (a value that differs from what reset goes back to:
the profile's, or the default), with their groups. To see what was changed for this subject, or
before saving the profile.

**Two columns** when the window is wide enough (1000 points or more): whole groups in each, split
so the columns are as even as they can be; narrower, one column. A block's rows start where its
title's text starts, after the arrow, so they read as its own. [D371](../decisions/371-rig-every-cameras-view-together.md)

**The rows** are the ones used everywhere ([13.3](#133-setting-controls)). Settings read when
tracking starts are greyed while tracking, with the reason, as in the cards
([5.5](#55-settings-while-tracking)). Steps are added and removed in Data pipeline, and the
Settings view follows.

### 13.3 Setting controls

**Sliders are the default** for a number with a range. In detail:

- **Sliders have − and +,** one at each end: `− ━━━●━━━━ +  58`. A press moves one step, the
  smallest change the value shows (one gray level for the pupil threshold); held, it repeats;
  Shift-click, ten steps. A run of presses is one edit, logged as one change, as the arrow keys are
  after clicking a slider. On a range, − and + move the end last used, drawn bold. A double-click
  still types a value. [D379](../decisions/379-typed-numbers-and-sliders-with-minus-plus.md)

- **Typed numbers:** some numbers aren't amounts but names: the network port (9010), which
  webcam (0, 1, 2), which monitor, a random seed. Nobody drags a slider to find port 9010, and the
  number next to one isn't "a bit more" of it. These are declared as typed (`ParamDesc::typed`) and
  shown as a box to type in, with − and + at its ends as a slider has them. So far: `remote.port`,
  `source.cameras.webcam.camera0.device`, `rig.screen.monitor`, the rendered eyes' `iris_seed`; a
  component's own are declared the same way as they come. A number without a range is a box
  already.
- **Named values:** a setting can name a value that means something special, shown as words in
  place of the number (`ParamDesc::named`): the rendered eyes' `threads` 0 is *All cores*.
  [D380](../decisions/380-special-values-shown-as-words.md)
- **Turns:** a choice whose values are clockwise turns in degrees (`ParamDesc::turns`, declared
  with `Settings::AsTurns`: a camera's rotation) is drawn as buttons side by side, each an up arrow
  turned by that many degrees, with the degrees beside it (↑ 0°, → 90°, ↓ 180°, ← 270°): the arrow
  is where the top of the camera's sensor ends up in the image shown. The one in effect is in the
  accent color; to the right of the buttons, when there is room, a note says "arrow: the camera's
  up", and in a narrow column the degrees are left out (the tooltip has them). Wherever the setting
  is drawn: the Cameras tab and Settings · Rig. [D427](../decisions/427-the-rotation-as-buttons-with-arrows.md)
- **Lists of points:** a text that holds points, "40 -14 -24; 40 46 -24", declares its fields
  (`ParamDesc::points`: forward, left, up) and its units; the row shows the fields' names, a row of
  number boxes per point, each with a button that removes it, and **Add** (a copy of the last, to
  change). It's stored as that text, which is what profiles, scripts and the
  remote API see. No setting declares one now: the rig's lights are a list of their own (the next item). [D374](../decisions/374-profiles-no-longer-choose-the-adjust.md)
- **The rig's lights** are drawn as the cameras are, from the same declarations: per light a block with the rows a camera's card has, **Place (x y z, mm)**, **Angles (yaw pitch,
  deg)** and **Aim**, then its **Beam**. How many there are is changed alike for both (`CountControl`): **Add camera** and **Add light** on one row near the top of the Rig, and a Close icon at the top right of each camera's and light's card (*Remove this camera.*, *Remove this light.*) that is live only on the last (one added is the last, the last is the one removed, the others keep their numbers). Both are greyed at the limits (0 to 32 lights; the cameras' type's own) and where the count's setting can't change now (its declared `live`: the cameras', read when tracking starts; the lights', not while recording), the tooltip saying why. Adding a light puts it where the last one is, pointing at the nearer eye, with the last one's beam. A camera's card has the same three rows (its angles have the roll too). Place and Angles
  are groups (below) over the declared settings, so their limits, units, locks, resets and the forward distance shown from the typical cornea's tip are the declarations'; the
  boxes have bare numbers and the label says what they are. The Aim row is one control (`draw_aim_control`) under any Angles row whose Place names it (`GroupDesc::aim`): a choice of *At the left eye*, *At the right eye*, *At the
  point between the eyes* and *Custom angle* over the yaw and pitch of the row above, which is always visible. Choosing an eye writes the yaw and pitch that point at it from the place; typing the
  angles picks *Custom*. The choice shown is the one the stored angles match (within a quarter of a degree), else Custom, so nothing but the angles is stored; a thing that shows an eye
  keeps pointing at it when its place is edited, and a custom one keeps its angles. The rig's 3D view draws each light's axis, and its beam as faint lines about it, as it draws a
  camera's axis ([D515](../decisions/515-the-cameras-aim-row-and-the-rigs-3d-shapes.md), [D539](../decisions/539-cameras-and-lights-are-declared-and-drawn-alike.md)). The settings are `rig.lights` (how many) and `rig.light<N>.x`, `.y`, `.z`, `.yaw`, `.pitch`, `.beam` (PLUGINS-SPEC 8.9.1).
- **Labels** are the declared labels, in words. Under a camera's block, a camera's settings are
  labelled without the camera: *ROI*, not *Camera0 roi x*.

**Groups.** Settings that are one thing are declared as a group of a kind, drawn as one row:

| Kind | Parts | The row |
|---|---|---|
| Rectangle | x, y, width, height | `x 120   y 80     400 × 300 px` |
| Size | width, height | `1280 × 720 px` |
| Point | x, y | `(320.0, 240.0) px` |
| Place | x, y, z | label `Place (x y z, mm)`, boxes `40   −14   24` |
| Angles | yaw, pitch (and roll) | label `Angles (yaw pitch roll, deg)`, boxes `0   0   0`; with an **Aim** row under it when a Place names it |
| Range | min, max | a slider with two handles, `4–80 px` |

- **Every row's reset at its end:** a checkbox, a menu, a typed number or a group has its reset
  where a slider has it, at the row's right end, shown when the value differs.
  [D371](../decisions/371-rig-every-cameras-view-together.md)
- **One row:** one label, one tooltip (the group's help, then each part's), one dot, and one reset
  for all its parts. Where a row is too narrow for the part names (a card at the side), the boxes
  stand alone, each with its units, and the tooltip names them (a Place's and Angles' boxes always do: the label names the parts and the units). Each part is a number box, dragged sideways or typed; right-click on a part
  resets that part only. A range is a slider with two handles, sliders being the default.
- **Set together:** a change to a group is one change: one settings version, one line in the log,
  checked as a whole before any part applies ([13.5](#135-what-the-core-needs)): a range's min at
  most its max always, and whatever check the group declares. The interface keeps a rectangle on
  its camera's sensor (its boxes stop at the sensor's edges, and an edge moves back when a size
  grows past it), and the sources cut an ROI to the sensor; no source declares a sensor check of
  its own yet. The ROIs and eye regions are declared from 0 to 100,000, but are not sliders.
  [D381](../decisions/381-settings-that-are-one-thing-are-groups.md)
- **Resized, a rectangle keeps its center:** changing its width moves its left edge by half the
  change.
- **The parts are settings of their own:** `eyes.left.x` is `eyes.left.x` in profiles, scripts, the
  remote API and the logs. A group is a declaration over them.
- **A group's named value:** an eye region with all parts 0 shows *Automatic*, with **Set** (it
  becomes the region in use, to change); a camera's ROI with all parts 0, *Whole sensor*, with
  **Set** (the whole sensor). A part's own named value shows in its box: a Spinnaker ROI's x and y
  at −1, *centered*.
- **A group's preview:** each part keeps its own (the pupil's two radii each draw
  both circles, their own end bold), and the range shows the one of the handle in use: both
  circles, the end being dragged bold ([8.2](#82-subject-parameters)).
- **Everywhere settings are drawn:** the Settings view, the cards, System, Rig and Eyes. In the
  Cameras view, the ROI and the eye region are the rectangle row, found by their group (though
  finding a camera's settings' prefix looks for `roi.x` and `exposure` by name); its arrows,
  step, Center eye and Full sensor are next to it (commands, not settings).

**The groups declared:**

| Group | Parts | Kind |
|---|---|---|
| `eyes.<eye>` | `x`, `y`, `width`, `height` | rectangle; all 0: automatic |
| `<the source's address>camera<N>.roi` (synthetic, rendered, Spinnaker) | `x`, `y`, `width`, `height` | rectangle in the sensor; x and y −1: centered, width and height 0: the whole sensor, where the source offers them |
| `<the source's address>camera<N>.size` (webcam) | `width`, `height` | size; default 1280 × 720 (below) |
| `source.cameras.rendered` | `width`, `height` (the sensor of a camera whose rig gives none) | size |
| `pipeline.sam.head.skin` | `opening_width`, `opening_height` | size |
| `rig.camera<N>` | `principal_x`, `principal_y` | point |
| `rig.camera<N>` | `x`, `y`, `z`, `yaw`, `pitch`, `roll` | place (the pose) |
| `source.varjo.cameras.simulated` | `rest_yaw`, `rest_pitch`, `rest_roll` | angles |
| `pipeline.glints.blob` | `min_area`, `max_area` | range |
| the blinks step (`events.blinks.status`) | `min_duration`, `max_duration` | range |

Most groups have a path of their own, which `settings.reset` and
`settings.begin_edit` take: `source.cameras.webcam.size`, `source.cameras.rendered.sensor`, `pipeline.sam.head.skin.opening`,
`rig.camera<N>.principal` and `.place`,
`source.varjo.cameras.simulated.rest`, and the glints' and blinks' ranges under their step
(`…area`, `…duration`); `eyes.<eye>` and the ROIs are as in the table.

**The pupil's size is no setting:** the smallest is the subject's kind of eye's (Settings, Eye model: its smallest pupil, as the cornea shows it, halved for a scale
that is off; 1 px while the camera is not known), the largest the iris's ([D175](../decisions/175-the-largest-pupil-is-the-iris.md)), which the rays look twice as far as. `pipeline.pupil.min_radius` went; a file that names it loads as before, without it.
[D382](../decisions/382-the-pupils-size-as-two-radii.md), [D595](../decisions/595-the-pupils-sizes-are-the-eye-models-with-room-for-a-scale-twice-off.md)

**The webcam's size** is what to *ask* the camera for, not a size it must have: the camera gives
the size it has nearest, and the source uses what it got (`source.describe` says it, and the
Cameras view shows it). 1280 × 720 is the common HD size ("720p") that nearly every webcam offers,
not one model's. The default is 1280 × 720 itself, with no 0 standing for it. When the camera
gives another size, the row says so ("asked 1280 × 720, got 640 × 480").
Later, a menu of the sizes and rates this camera offers, listed on demand (*Look for sizes*, as the
Teledyne source's *Look for devices*), since a camera is only taken at Start ([4](#4-setup)).
[D383](../decisions/383-the-webcams-size-is-what-to-ask-for.md)

### 13.4 Adding to the Data pipeline

The Add card shows the components not in use, one kind at a time, with a search and one line per
component. [D384](../decisions/384-the-add-card-by-kind-with-a-search.md)

```
ADD    [ Sources | Tracking | Calibration | Analysis | Sinks ]
[ Search: a name, what it does, what it gives…   ]

WHOLE FRAME ─────────────────────────────────────────────────────
Face (MediaPipe)        The face, its landmarks and the head's…[+ Add]
EYE IMAGE ───────────────────────────────────────────────────────
Iris size (typed in)    Pixel size from the iris's width     
‹component›                Needs ‹input› first: add ‹step›        (greyed)
▸ In use: add another
```

- **One add button per kind:** **+ Source**, **+ Tracking step**,
  **+ Calibration**, **+ Analysis step**, **+ Sink**. Each opens the card at its kind; the segments at
  the top switch kinds. They're a row above the diagram, in the order the data goes:
  the calibration and analysis bands are drawn only when they have a step,
  and a button must be there before the first one is added. With the Plugins tab ([PLUGINS-SPEC 21.5](PLUGINS-SPEC.md#215-the-plugins-tab)),
  each lists only plugins that are on.
- **Sources** and **Sinks:** what's there now and where to change it (the source from its box), and
  one line each saying that adding another comes later. [D385](../decisions/385-sources-and-sinks-are-add-card-segments.md)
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
- The note that a step's component is swapped in its card (*Component*) is one line at the end.

**The short line:** a third description next to the two of
[PLUGINS-SPEC 11.2](PLUGINS-SPEC.md#112-two-levels-of-description): what the component gives, in at
most 60 characters ("Pixel size from the iris's width"), declared with the others
(`describe(name, summary, user, developer)`) and in `components.describe` as `summary`. Used here
and in the Settings view's step rows; a line that doesn't fit its row ends in "…". Every component has one.
[D384](../decisions/384-the-add-card-by-kind-with-a-search.md)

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

The answers of this section are in the log: [D386](../decisions/386-the-plugins-tab-goes-second.md), [D376](../decisions/376-settings-opens-at-profiles-every-time.md), [D379](../decisions/379-typed-numbers-and-sliders-with-minus-plus.md), [D377](../decisions/377-a-cameras-rig-numbers-in-its-block.md), [D378](../decisions/378-settings-view-opens-with-groups-open.md), [D385](../decisions/385-sources-and-sinks-are-add-card-segments.md), [D383](../decisions/383-the-webcams-size-is-what-to-ask-for.md), [D373](../decisions/373-all-settings-is-renamed-tracking.md).

## 14. Debug

- **Debug mode** (`debug.enabled`, off) is a system setting, first in Settings · System, in its own
  group, *Debug*. It's this computer's, like the folders ([SPEC 13.2](SPEC.md#132-layers)):
  profiles neither keep nor reset it, and the app remembers it for its own engine.
  [D234](../decisions/234-debug-images-and-debug-mode.md)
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
