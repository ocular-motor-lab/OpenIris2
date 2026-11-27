# Handover: the rig work

**Temporary. Delete this file when the work below is done.** Written 2026-11-27 by a Claude account that ran out of
credits, for a different Claude account that starts cold (it has none of the earlier conversation, memory or notes).

## The paste-in prompt for the new account

> You are taking over a software task for the PI (the project lead; use "they/them") in a git repository at
> `~/Developer/OpenIris2` (OpenIris 2, a C++ eye-tracking engine and app; GitHub `ocular-motor-lab/OpenIris2`, private;
> `gh` is logged in). The previous Claude account ran out of credits in the middle of the task. Read
> `docs/handover-rig.md` in that repository now and follow it: it says what is done, what is half done on an unmerged branch
> (never delete or archive that branch or its worktree), what the PI decided, what to do next, and the rules of this
> repository. Start by reading it and `gh issue view 10`, then check the state it describes (`git status`,
> `git worktree list`) and tell the PI in a few plain words where things stand before you change anything. Keep every
> answer short and plain: the PI is tired of jargon. Do not push, merge into `main`, or archive anything unless the PI says so.

## What the work is

The rig is the setup's geometry (each camera's pose and lens, the lights, the screen), kept as profile settings `rig.*`. A source
(the object that opens cameras and delivers frames) used to *offer* its own geometry and `Tracker::sync_rig` copied it into
`rig.*` by two rules and a comparison. That duplication was hard to follow. The design now (PLUGINS-SPEC 8.15, read it; the
branch below has the current text, `main` an older one):

| Fact | Owner | Kept in |
|---|---|---|
| Where the cameras and lights are, how each sees: pose, lens, mirror, `fixed_to`, `rotation`, `sees`; the lights; the screen | the rig | `rig.*`, the profile's settings |
| How many cameras there are, and their type (one type for all) | the rig | `rig.cameras`; the profile's `source.type`, shown as the *camera type* |
| Which device each camera is, how it runs: serial, ROI, exposure, gain, frame rate, trigger | the source | `source.<type>.*` |
| What a camera did | the frame, and the source's report | `FrameInfo` (`exposure_ms`, `gain_db`), `CameraReport` |
| A simulator's world: the subject's eye, how it moves, the camera's noise | the simulator | `source.<type>.*` |

## What the PI decided (put these in the decision log, `docs/decisions/`, next free number D508, with the spec edits)

1. The rig lives in the settings only; the live source object does not hold or offer it. Sources stay the source of frames and keep their own device settings.
2. **The rig says how many cameras there are** (`rig.cameras`); the source selection in the rig is just the camera type, one type for all, chosen when the profile is made, never changed in the Data pipeline.
3. **No rig pose, no rig templates.** A profile *is* a rig: to start from a rig like another, *Copy* its profile. *New* makes a profile from scratch (camera type + the rig the type gives + defaults). A camera has its own 3D pose; the slip correction could later apply per camera (not planned).
4. After the sources' offers are deleted (step 3), a new camera and a *New* profile get **one** declared default (today's: a camera 50 mm in front of the eyes through a mirror, a headset's). Other defaults (desktop from below, a headset camera looking up) are a possible later addition, never templates.
5. **A simulator draws the rig's cameras and lights as of Start** and keeps no arrangement of its own: its eye comes from the settings (`subject.population` and the subject's own), its cameras and lights from the rig, its image from the camera's sensor settings. The basic synthetic eyes are the 2D exception.
6. **Lights have a direction like cameras** (yaw and pitch, the cameras' convention) **and a beam angle** (default 37 degrees, the renderer's half-intensity angle); a light reaches an eye only inside its beam. No per-camera light lists. The engine's glint prediction ignores the beam for now; a reach test there belongs to the glint work (#12).
7. **Aim options are a UI affordance only:** a camera's or light's orientation can be chosen as *at the left eye / at the right eye / at the point between the eyes / custom angle*; the choice only computes the stored yaw and pitch from the position and the typical head's eyes (never the subject's measured eyes). The control shows the option the stored angles match, else Custom; moving something that shows an eye option re-aims it; a new light or camera starts aimed at the nearer eye.
8. Per-frame exposure and gain: the setting is what was requested; the frame carries what the camera actually used (NaN when it cannot say, never the request).
9. The camera graphic in the Rig tab becomes oriented 3D shapes (a camera body with a frustum, a light as a cone) with less text (#79).
10. Thresholding (the pupil threshold the brighter rendered pictures need) is its own issue, **#77**; do not work it into the rig steps.

## What is done

- **Step 0** (per-frame exposure and gain, the camera report): on `main` (`5fe2750`), pushed.
- **Step 1** (`rig.cameras`, each type's limits, add/remove camera and camera type in the Rig tab, New and Copy profile): on `main` (`8030fdf`), pushed; issue #71 closed.
- `origin/main` is at `8030fdf`; local `main` is 10 commits ahead of it (other sessions' merges, unpushed). **Push only when the PI says.**

## What is half done: step 2 and more, on an unmerged branch

- **Branch `claude/confident-feistel-f1fdea`, worktree `/Users/jorge/Developer/OpenIris2/.claude/worktrees/confident-feistel-f1fdea`.** About 11 commits ahead of `main`, 7 commits behind it (at the time of writing), **not pushed**. It is the only copy of the work: **do not archive the session, remove the worktree, delete the branch, or run `git worktree prune`.** If you may not use that worktree, push the branch (`git push origin claude/confident-feistel-f1fdea`) only after asking the PI.
- It holds: 2A (the sync is cut, built-in profiles carry their rig values, `rig_origin` gone), 2B (the rendered eyes draw the rig's cameras and lights), the light's direction and beam, the shared Aim function and control, the Rig graphic (#79), the DPI bench's single light, the goggles' pupil threshold, and the camera Aim row (#78, may be half done).
- **Read `docs/handover-rig-step2.md` ON THAT BRANCH first.** The session that built it was asked to commit everything and write it. If it is missing, run `git status` in that worktree and commit any uncommitted files as a WIP commit before doing anything else.
- Unverified by anyone: Spinnaker, Varjo and the webcam on hardware; the app's New and Copy popups by clicking; anything not looked at in the running app.

## What to do next, in order

1. Check the state above and tell the PI where it stands, in plain words.
2. Bring the step 2 branch to green: merge `main` into it (expect conflicts in the specs: `main` split the decision history out of every spec into `docs/decisions/`, issue #60/#61: keep the branch's 8.15 text, in present tense, no dates, no quotes), build, run the full ctest and compare with `main`'s baseline, **look at the running app** on a rendered profile and a one-camera-per-eye profile. Report to the PI: every test whose numbers changed and why, what each workaround in it is for (see #77).
3. When the PI says, merge it into `main` with a **merge commit** (never squash). Push only when the PI says.
4. **Step 3 (#73):** delete the sources' rig offers (`camera_rig()`, `rig_shared()`, `camera_key()`, `rig_key()`, `eye_population()`, about 26 overrides in 10 source classes and 5 test sources), `rig.origin`, the one-off profile writer step 2 used (if it is still there), and raise the plugin API version. Then a new camera and *New* get the one declared default.
5. Finish #78 (camera Aim) and #79 (graphic) if the branch left them open; keep #77 separate.
6. Add the decision-log entries for the ten decisions above, update the specs in the same commit (PLUGINS-SPEC 8.14/8.15, UI-SPEC, `docs/remote.md`, ENGINE-SPEC), tick the checklist in issue #10, and **delete this file**.

## Rules of this repository (the PI's, learned the hard way)

- **Rebuild mode:** no backward compatibility anywhere: no aliases, old forms or conversions; when you delete something remove every use (code, tests, profiles, docs).
- **Shared checkout:** other Claude sessions edit `~/Developer/OpenIris2` at the same time. Never `git stash` or reset it; commit only your own paths (`git commit -- <paths>`); do your work in a worktree of your own. At the time of writing these files are *someone else's* uncommitted work in it: `src/core/config/settings.cpp`, `engine/commands.cpp`, `engine/tracker.cpp`, `include/openiris/{commands,output_store,settings}.hpp`, `plugins/component_catalog.cpp`, `src/remote/*`, `src/tools/serve.cpp`, `tests/CMakeLists.txt`, `tests/test_remote.cpp`, and two `sample-videos/*.json` files the tests rewrite. Leave them.
- **Merges:** merge commits only, never squash or rebase (recordings store the commit id that built them). Work on `main` or in short-lived worktree branches. **Push only with the PI's say-so, each time.**
- **Tests:** run `ctest` on `main` first for a baseline: a few tests fail on `main` for unrelated reasons (the head-following test, the OMLab ARKit test, and an uncaught-exception log test that comes and goes). **Never retune the model or loosen a tolerance to make a test pass:** report what broke and ask the PI.
- **Specs** state the current design in the present tense: no dates, no "the PI said", no numbered open questions. Decisions go in `docs/decisions/` (one short file each, `# Dn. Title`, date, who) in the same commit that edits the spec. The plan lives in GitHub issues and milestones; commit messages end with the issue (`#NN`); a session on an issue is titled `#NN ...`.
- **Do not hardcode to make something look good;** if something is a special case, say so plainly. Never absorb an error silently (a visible residual is wanted, not a hidden correction).
- **Build:** `docs/building.md` (`cmake -S . -B build -G Ninja && cmake --build build`, then `ctest` in `build`); each worktree has its own `build`. Keep repositories out of iCloud folders; the app's recording smoke tests write into iCloud Documents, so keep them short and delete them.
- **Hardware:** Spinnaker (FLIR cameras) and Varjo (headset, Windows) cannot be run on this machine: build them and say plainly that they are untested.

## How the PI likes to work

Short, plain answers; one question at a time, with a recommendation; honest opinions when asked; report what you verified and what you did not; no jargon. The PI is the final say on design; ask when a design question is not answered by 8.15 or an issue.

## Where more detail is

- GitHub issues: **#10** (umbrella, checklist), **#72** (step 2), **#73** (step 3), **#77** (thresholding), **#78** (camera aim), **#79** (rig graphic); #71 is closed.
- `docs/spec/PLUGINS-SPEC.md` 8.14 and 8.15; `docs/spec/UI-SPEC.md` (Rig tab, Cameras tab); `docs/decisions/` (the log).
- On this computer only, if the same user account is used: the earlier Claude's memory `~/.claude/projects/-Users-jorge-Developer-OpenIris2/memory/rig-source-camera-design.md` (every rig decision in order) and `~/Library/Application Support/Claude/side-session-notes/local_ceeb74ff-47ea-4283-af25-1d87966e7f2b/rig-source-camera-factory-findings.md` (an independent review of a larger design that was *not taken*; useful only if that design comes back).
