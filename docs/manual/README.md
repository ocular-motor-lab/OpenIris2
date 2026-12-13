# The OpenIris 2 manuals: structure, sources, checks and media

**A proposal for the PI** ([#61](https://github.com/ocular-motor-lab/OpenIris2/issues/61), the public
documentation; its first pages are [#63](https://github.com/ocular-motor-lab/OpenIris2/issues/63), the
freeze; the SDK is [#100](https://github.com/ocular-motor-lab/OpenIris2/issues/100)). The pages marked
*written* below exist and are tested; everything else is the plan for 0.7. Nothing here is decided until the PI says
so: the questions are at the end.

**In one paragraph.** Two manuals, one for the researcher who uses the app and one for the plugin author, written as
plain markdown in this folder. What the engine can say about itself (every command, setting, output and
component, with its text) is **generated from the engine's declarations**, so the app's help and the website show
the same words; what only a person can say (the introductions, the tutorials, the why) is written by hand
and never repeats a fact the engine owns. **Tests keep it true:** the generated pages must be current, the names in the
text must exist, and **every example runs**, against an engine of its own, in `ctest`. Movies and gifs are
**made by recipes** that drive the engine, are kept small in the repository, and are listed in a manifest that says when the code has moved on
from them.

## The two manuals

### The user manual: for a researcher using the app

| Part | Pages | State |
|---|---|---|
| Start here | What OpenIris 2 is, what it needs, [what is promised](../interfaces.md) | 0.7 |
| Install | Packages, building from source (from [building.md](../building.md)) | 0.7 |
| Getting started | The first run with no camera (synthetic eyes, the demo video): track, record, open the folder. **First movie** | 0.7 |
| **Recording guide** (for the person who runs sessions) | [Record a session](user/record-a-session.md): the start screen to a saved recording, what to watch, the disk, marks. [Calibrate](user/calibrate.md). [When something goes wrong](user/when-something-is-wrong.md) | *written*, from the app's code of 2026-11-30; no pictures yet |
| **Profile guide** (for the person who sets up a rig or an experiment) | [Set up a profile](user/profiles.md): what it holds, New, Save as, the profiles that come with the program. [The rig and the eye model](user/rig-and-eye-model.md), with the cameras' calibration. [The data pipeline](user/data-pipeline.md), plugins and system settings. One generated page for each step comes at 0.7 | *written*, same |
| **Read the data** | [The recording folder](user/recording-folder.md): its files, the samples, the sidecar, events and marks, frames and videos, the calibration. Units, axes and clocks (after [#96](https://github.com/ocular-motor-lab/OpenIris2/issues/96) lands). Reprocessing | *written*, one section to complete |
| **Script it** | [Script the engine](user/script-the-engine.md) (the remote API). [The clients](user/clients.md): Python, MATLAB, C shared memory, UDP, LSL. Recipes: a stimulus program, gaze-contingent control, EEG | *written*; recipes 0.7 |
| Reference | [The stable commands](reference/commands.md) and [the stable settings](reference/settings.md), *generated*. Outputs, steps, built-in profiles: generated; each page appears when its first item is promised, all of them at 0.7 | 2 *generated*; the rest 0.7 |
| Troubleshooting, glossary | | 0.7 |

### The SDK manual: for a plugin author

The reader writes C++ against the plugin SDK ([PLUGINS-SPEC 22](../spec/PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2)), an
archive that comes with each release.
Plugins are C++ modules; a model trained in Python is exported to ONNX and run by a C++ step; there are no Python plugins
([#100](https://github.com/ocular-motor-lab/OpenIris2/issues/100)).

| Part | Pages |
|---|---|
| Part | Page | State |
|---|---|---|
| What a plugin is | [The front page](sdk/README.md): the architecture in brief; **the version policy, stated first:** the C++ interface is *not promised*, a plugin is rebuilt for each OpenIris 2 version (performance first, [D116](../decisions/116-plugin-interface-favors-performance.md)), while what a plugin *declares as data* (outputs, settings, components, profiles) follows the marks of [what is promised](../interfaces.md) and starts as `changing`; the license | *written* |
| Get the SDK | [Get the SDK](sdk/get-the-sdk.md): which archive, what is in it, the compiler, `find_package(OpenIris2)` | *written* |
| The first plugin | [The first plugin](sdk/first-plugin.md): the example plugin ([`tests/kit/example`](../../tests/kit/example/CMakeLists.txt)) file by file, built, installed, seen in the program | *written* |
| Write a step | [Write a step](sdk/write-a-step.md): an eye step and a frame-set step, what a step declares and does, settings, the habits that keep it fast, a model through ONNX | *written* |
| Test, package, install | [Test, package and install](sdk/test-package-install.md): loading a plugin into the program, a check program, the plugins folder, giving it to another lab, the license | *written* |
| Write a source | Cameras, files, a headset: frames, the rig, the clock | next |
| Write a calibration | Procedures, targets, models, the calibration record | next |
| Write an analysis | Events, steps that read over time or ahead | next |
| Outputs and profiles as data | Output definitions (fields, units, signs, status), profile files, settings with their marks and texts | next |
| Reference | The components' `developer` text, the definition format, the SDK's CMake functions: *generated* | next |

Every `cpp`, `cmake` and `json` block of an SDK page is a **verbatim excerpt of a file of the repository**, mostly the
example plugin, which the SDK's test builds against an installed copy, loads and runs, so the guide cannot show code that no
longer compiles. The block says `from=FILE` after its language (`cpp from=tests/kit/example/plugin.cpp`), a line `// …` stands for lines left out,
and `manual.py check` verifies that the block's lines are in the file in order and unchanged, taking off the indent of a
class if the block does. A block with no `from=` fails the check. Commands (`bash`) are written by hand.

## Where the facts come from

| Source | Gives | Becomes |
|---|---|---|
| **The engine's declarations** (`remote.commands`, `settings.describe`, `outputs.describe`, `components.describe`) | Each command's help, states and mark; each setting's path, type, units, default, range, help and mark; each output's definition; each component's `user` and `developer` text, what it reads and gives | The *reference* pages, generated; the app's help pages, read straight from the same declarations |
| **The ledger** [interfaces.md](../interfaces.md) and `interfaces/promised.txt` | What is stable and what is changing | The "What is promised" box at the top of a page, and which items the reference lists |
| **The files and examples of the repository** | The example plugin, the clients, a recording the examples make | The code blocks of the pages |
| **A person** | Why, in what order, for whom; what to do first | Everything else: introductions, tutorials, recipes, explanations |

**Why the app's help and the website cannot differ.** Both are made from the declarations: the app reads them, the
site generator reads the pages generated from them, and a test fails when a committed page is not what the engine says
now. The text is one; what each does with it (the app draws it in its own window, the site as a page) is theirs. The
hand-written pages never repeat a default, a range or a help text: they link to the generated page, where it is
always current.

**What the reference lists.** Only what is promised: today the 28 commands and 12 settings the ledger marks stable. A
committed page changes when something is promoted, not each time anyone adds a setting, so the check does not make
every other change wait on the docs. At 0.7 the website is built with a generate step that takes everything, `changing`
items marked as such.

**A limit worth knowing.** The declarations' texts were written for us. Many command `help` strings cite spec
sections (`PLUGINS-SPEC 20.4`) and the first-time reader cannot follow them. The generator shows them as they are, so
the gap is visible; the cure is to rewrite the declarations' text for the reader before 0.7, once, in the code, where the
app's help gets it too.

## Where the text lives, and the format

**In this repository, in `docs/manual/`.** A change to the engine and to its page then go in one commit, `ctest`
checks them together, and the manuals have the history of the code. The website is built from
this folder ([below](#the-website)): it has no copy of its own.

```
docs/manual/
  README.md            this page: later the manuals' front page and table of contents
  user/                the user manual's hand-written pages
  sdk/                 the SDK manual's hand-written pages
  reference/           generated: never edited by hand
  media/               recipes (.py), the small media they make, manifest.tsv
scripts/manual.py      generate, check, examples, media
```

**A page is plain markdown that a site generator and the app's help can both read** (GitHub's, nothing else):

1. One `#` title, first. A generated page starts with a comment that says so, then the title.
2. Headings, paragraphs, bullet and numbered lists, tables, `inline code`, emphasis, links, images, fenced code blocks, and
   `>` quotes for a boxed note. **No raw HTML**, no footnotes, no extensions of any generator.
3. Every code block says its language: `python`, `bash`, `matlab`, `c`, `cpp`, `cmake`, `json`, `text`…
4. Every image has alt text, and is in `media/`.
5. A link to another page is relative and ends in `.md` with an anchor where it points into the page. `check` follows each one.
6. A page does not talk about promises: what the reference lists is what scripts and recordings can rely on, and
   that is not said on the page (the ledger, [interfaces.md](../interfaces.md), is not on the website).
7. Titles and the first paragraph say what the page is for in the reader's words. The page does not retell the specs: it links.

## How a page is checked against the code

`python3 scripts/manual.py check` (and `ctest`, "manual: the reference is current…"), against an engine it starts in a
home folder of its own (it touches nothing of the person's):

| Check | Fails when |
|---|---|
| **The reference is current** | a generated page is not what the engine says: a command's help changed, a setting was promoted, a default changed. `manual.py generate` writes it again; the diff is the change |
| **The names exist** | a `` `command.name` `` or `` `setting.path` `` or `` `oi/output/id` `` in a page's text is not one of the engine's: a rename that left a page behind |
| **The page rules hold** | a page breaks the format above |
| **The links lead somewhere** | a link or image points to a file or a heading that is gone |

`python3 scripts/manual.py examples` (and `ctest`, "manual: every example of every page runs") runs the examples,
below. Between them, a fact in a page is checked when it is a *name*, a *list the engine owns* (the example that
prints the sidecar's keys shows them in the page, so a new key fails it) or something an example *does*. A sentence
about how it works, or why, is not checked; that is the page's author's, and a release's checklist reads every page again.

## Examples that run as tests

A code block marked `run` is run; a `text output` block right after it is what it must print, line by line, where `…`
stands for anything:

~~~text
```python run
from openiris2 import OpenIris
with OpenIris() as oi:
    print(oi.status()["state"])
```

```text output
idle
```
~~~

- **An engine of its own.** Each page gets a fresh `openiris2-serve` on a free port in an empty home folder. The page
  says port 9010 and the test replaces it (and the Python client's default) with the engine's, so the example the
  reader copies is the one that ran. What one block of a page does to the engine, the next sees.
- **`in=recording`** (`` ```bash run in=recording ``) runs inside the newest recording the page's earlier examples made, so a
  page makes a recording once and reads it many ways.
- **Languages:** Python (standard library, or a package the machine has), `bash` (with `jq` and the like when installed),
  and C (compiled against `clients/c`). An example that needs something the machine lacks is *not run* and the test says
  so; it is never silently passed.
- **Not run: MATLAB** (no MATLAB on the test machine): `clients/matlab/test_client.m` does the same by hand, and the page
  says so.
- **Cost:** about ten seconds for all of them, serial (they use the shared-memory name). Examples use 100 Hz synthetic
  eyes and a second or two of recording.

## Media: movies and gifs

**Made by recipes, never by hand.** A recipe is a script in `media/` (`NAME.py`) that starts from nothing and drives the
engine through the Python client: it sets the settings, tracks, asks for the eye images and the samples, and draws
or plots what it got. `python3 scripts/manual.py media NAME` runs it against an engine of its own and writes the file. Two
exist, and are in the pages:

| Media | Recipe | In |
|---|---|---|
| ![Both synthetic eyes, with the pupil the tracker found drawn on each](media/eye-tracking.gif) | [eye-tracking.py](media/eye-tracking.py): 4 s of both synthetic eyes with the pupil's circle and center from each frame's sample, 192 kB | [clients](user/clients.md) |
| ![A pupil position trace with two marks](media/samples-and-events.png) | [samples-and-events.py](media/samples-and-events.py): records, marks two moments, reads the folder back, plots it, 39 kB | [the recording folder](user/recording-folder.md) |
| [home-eyes.mp4](media/home-eyes.mp4) (8 s, 840 kB) | [home-eyes.py](media/home-eyes.py): starts **the app** on the Torsion video profile on its Eyes tab, which saves its window fifteen times a second, and ffmpeg cuts the two eye pictures out (a crop at fixed fractions of the window) and makes the movie: the two eyes side by side with the eyelids, the iris pattern and the pupil drawn, on the stretch where the head rolls. **The eyes are a real person's** (the demo video) | [the home page](../index.md) ([D561](../decisions/561-the-home-page-shows-the-two-eyes-then-the-rig-eye-model-and-pipeline-large-then-a-picture-for-each-other-goal.md)) |
| [app-not-tracking.py](media/app-not-tracking.py) | The app's screens when it tracks nothing, so a busy computer does not matter: the start screen, the settings' views of the rig, the eye model and the pipeline (cut to the Settings window), and three parts of screens for the home page's tiles | [the guides](user/README.md), [the home page](../index.md) |
| [app-monitor.mp4](media/app-monitor.mp4) (6 s, 500 kB) | [app-monitor.py](media/app-monitor.py): starts **the app** on the Torsion video profile on its Monitor tab, which saves its window twelve times a second (`--frames`), and ffmpeg makes the movie: the eyelids and the iris pattern on each eye and the horizontal, vertical and torsion traces, on the stretch of the demo video where the head rolls (the torsion oscillates like a sine wave) and the eyes make saccades. **The eyes are a real person's** (the demo video) | [the home page](../index.md) |

**Regenerating when the app changes.** A synthetic run is not byte-identical (the eyes move in real time, a GIF encoder differs by version),
so the check is not "the same bytes". `media/manifest.tsv` has, for each file, its recipe, the commit it was made at,
and the paths its picture depends on (`depends:` in the recipe's header). `manual.py media --stale` lists each file
with commits on those paths since, and the release checklist regenerates them: *a command and a diff, then look at it*.
`manual.py media --check` (in `ctest`) fails for a file without a recipe or a manifest row, a recipe whose file is
missing, a page that shows an image that is not there, or a size over the limit.

**Where they are kept, by size.**

| What | Kept | Limit |
|---|---|---|
| A gif, a still (png, svg), a short movie (mp4, H.264) | **In the repository**, beside its recipe | 1 MB a file, 10 MB all; a gif 640 px wide or less, 12 pictures a second or fewer, a few seconds; no sensor noise (it costs a GIF 3 MB: the recipe turns it off, and says so). A movie of the app is 1280 px wide, 12 a second, 6 s: 500 kB |
| A long movie, or a long run | **Outside it**, with the website; the page shows a small gif or still in the repository as its poster and links to the movie; the manifest has the URL | none in git |
| A real recording | **Never in the repository**: they live in `~/Developer/OpenIris2-recordings`. A recipe may use one only if it skips cleanly when it is absent | |

**Which pages need one first.** *Getting started* (a movie: the app tracking the synthetic eyes, then recording); the
calibration page (the targets, the eye following them); *the recording folder* and *the clients* (done: the two above);
and each step's help page (the setting's preview moving on an eye).

**The app's own screens in motion: built.** The headless engine and the Python client give everything the app *measures*;
the app's windows come from the app itself: `OpenIris2 --smoke N --frames DIR` saves a picture of its window into `DIR`
twelve times a second (`--frame-rate`, `--frames-from` to skip the first seconds of tracking), after `--profile`, `--view`, `--settings`, `--step`
and the other flags have opened the screen; a recipe runs it in a home folder of its own and `ffmpeg` makes the movie
(`# runs: app` in the recipe's header, `manual.py media --app PATH`). `--screenshot FILE.ppm` still writes the last still.
A calibration or a dragged slider in motion is the same recipe with the flags that open it (the targets are another window, not in the pictures).
The plan's (b) of 2026-11-28, taken up when the home page needed a movie ([D556](../decisions/556-the-app-saves-frames-and-the-home-page-shows-it-on-the-demo-video.md)).

**People.** Video of a real participant's eye or face is *data of a person*: a public page shows synthetic eyes, or
a recording of a person who has agreed to be shown, and the manifest's `people` column says which (a recipe's `# people:` line).
The one exception is the demo video, a real person's eyes (the sample videos, [CC BY 4.0](../decisions/554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md)),
which the PI asked to show on the home page on 2026-11-30; who is in it and that they agree is the PI's to confirm.

## The website

The manual, with a few reference pages, is the website at <https://omlab.berkeley.edu/OpenIris2/>, made with MkDocs and the
Material theme as the site of OpenIris is ([D555](../decisions/555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md)).
It reads the pages where they are: there is no copy.

| File | What it is |
|---|---|
| `mkdocs.yml` | The theme, the menu (`nav`) and `exclude_docs`, **the list of what is public**: a file of `docs/` that is not on it is not published, so a new spec or note stays private until someone adds it |
| `docs/index.md` | The home page, for the site only (it has HTML GitHub shows as it is); the goals are there |
| `scripts/site_hooks.py` | What the pages, written for GitHub and the tests, need to be a site: a link to a file that is not published (a spec, a decision, a source file) becomes plain text while the repository is private, and a link into it once `repository_public` is true; the words after a code block's language (`run`, `output`) are dropped |
| `docs/requirements.txt`, `docs/stylesheets/`, `docs/images/logo.svg`, `favicon.png` | The tools, pinned, and OpenIris's look |
| `.github/workflows/docs.yml` | Builds the site (`--strict`) on a pull request and, on a push to main, publishes it on GitHub Pages; runs only when a file on the list changes |

**Preview and check**, in a virtual environment:

```bash
pip install -r docs/requirements.txt
mkdocs serve                 # http://127.0.0.1:8000/OpenIris2/, reloads as a page is saved
mkdocs build --strict        # what the workflow runs: a broken link or anchor fails; writes site/ (not kept in git)
```

**Publishing is a push of main** that changes a file on the list (about two Actions minutes: the repository is private).
Before it: `mkdocs build --strict`, `python3 scripts/manual.py check`, and a look at the preview. **To publish another
page:** put it on the list in `mkdocs.yml` and in the menu, and in the `paths` of the workflow. **When the repository is
public:** set `repository_public: true` in `mkdocs.yml` and add the `repo_url` lines its comment gives.

## What is built, and what is next

| | State |
|---|---|
| This proposal | written |
| `scripts/manual.py`: generate, check, examples, media | built; three `ctest` entries ("manual: …") |
| The reference: 28 commands, 12 settings | generated, current |
| User pages: the recording folder, script the engine, the clients | written; their examples run (MATLAB's are shown, not run) |
| Two media | made by recipes |
| [The website](#the-website): `mkdocs.yml`, the home page, `scripts/site_hooks.py`, `.github/workflows/docs.yml` | built; `mkdocs build --strict` passes; not published until main is pushed with it |
| [interfaces.md](../interfaces.md): each surface's *User doc* column | points at these pages (and, for what they do not say, at [remote.md](../remote.md) and [file-formats.md](../file-formats.md)) |
| The profile's user doc | [Set up a profile](user/profiles.md), written (the ledger points to it); the file's own keys are not written down yet |
| Units, axes and clocks | after #96 lands: one section of the recording page and its examples |
| The SDK manual: the front page and four pages | written, their code checked against the example (`from=`); the other parts are next |
| Everything else marked 0.7 above, the site's release | milestone 0.7 |

## Questions for the PI

1. **Movies:** a short one (an mp4 up to 1 MB) is kept in the repository like a gif ([D556](../decisions/556-the-app-saves-frames-and-the-home-page-shows-it-on-the-demo-video.md));
   where do the longer ones live (a website's media folder, release assets of the repository, a bucket)? I suggest the
   website's, linked from the manifest.
2. **The app's motion:** (b) is built (above), taken up for the home page's movie.
3. **The old reference pages.** [remote.md](../remote.md), [file-formats.md](../file-formats.md),
   [plugins.md](../plugins.md) and [building.md](../building.md) are the lab's reference as it grew. I did not touch
   them: other branches change them now ([#96](https://github.com/ocular-motor-lab/OpenIris2/issues/96)). In 0.7 I would
   fold each into the manual (the command table becomes the generated reference; the file formats become the recording
   page's reference part; `plugins.md` becomes the generated steps), so that **each fact has one home**. Agreed?
4. **The site generator:** MkDocs with the Material theme, like OpenIris's, decided
   ([D555](../decisions/555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md)); the format above did not change.
5. **Real recordings in public pages:** the rule above (synthetic, or a consenting person, said in the manifest). OK?
6. **The license** is decided
   ([D554](../decisions/554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md)): AGPL-3.0-or-later with no
   plugin exception, so the SDK manual tells plugin authors that a plugin that links the core is covered by it.
   The clients are MIT; the docs and sample videos CC BY 4.0.
