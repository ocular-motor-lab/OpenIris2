# D555. The website is MkDocs with the Material theme at omlab.berkeley.edu/OpenIris2, built from `docs/` by a workflow, from a list of what is public

- **Date:** 2026-11-30
- **Who:** the PI
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Follows:** [D554](554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md) (the license, the last blocker named for publishing), [#61](https://github.com/ocular-motor-lab/OpenIris2/issues/61) (the public documentation)

## The decision

1. **The generator and the place.** MkDocs with the Material theme, set up like the lab's site of OpenIris: `mkdocs.yml` at the root, `docs/requirements.txt` with pinned versions, `docs/` the source, and the site at `https://omlab.berkeley.edu/OpenIris2/` (this repository's GitHub Pages, set to build from a workflow; the custom domain comes from the organization's pages repository, as for `/OpenIris/`). The manual stays in `docs/manual/`: the site has no copy of it.
2. **What is public is a list**, `exclude_docs` in `mkdocs.yml`, and a file that is not on it is not published. First version: the home page; the manual (`docs/manual/`, every page but its README, and the recipes and media its pages show); the ledger of what is promised (`docs/interfaces.md`), the remote protocol (`docs/remote.md`) and the file formats (`docs/file-formats.md`), which the manual's pages already point to; the logo, the favicon and the stylesheet. Not published: the specifications, the decision log, the roadmap, the building, plugin, hardware and references pages, the outputs' definitions, the notes.
3. **A link to a file that is not published** becomes plain text on the site while the repository is private, and a link into the repository when `repository_public` is set in `mkdocs.yml` (`scripts/site_hooks.py`; 98 links in the first build, nearly all citations of a spec section or a decision). The pages are not edited: GitHub shows them as they are. The same hook drops the marks after a code block's language (`run`, `output`, `in=recording`), which only the manual's tests read.
4. **The look is OpenIris's:** its stylesheet, logo (the eye with the tracking cross) and favicon, copied; the header says OpenIris 2.
5. **The home page** states the goals: any camera and light configuration; any eye model; any tracking and calibration pipeline; fast and accurate (the latency the specification measures; accuracy not yet quantified); from webcam models to infrared tracking; live cameras or videos; every platform and plugins; the interface apart from the engine; timing by the hardware's clocks when it gives them. Its pictures are the manual's, made by recipes on synthetic eyes.
6. **Publishing** is `.github/workflows/docs.yml`, as for OpenIris: `mkdocs build --strict` on a pull request; on a push to main, that build and then the deploy. It runs only when a file on the list changes. The repository is private, so each run costs about two minutes of Actions time (the original's two jobs took 21 and 27 seconds, each billed a minute at least). Nothing is public until a push of main carries the workflow.

## Considered and not taken

- **A workflow run by hand only,** like `windows-package.yml`: no minutes unless someone clicks, and a push publishes nothing. The PI took the original's, a push of what changes the site.
- **The manual alone,** or **everything but the specs and the decisions:** the first leaves the manual's own links without a target; the second puts `plugins.md` (written for us) and the notes' neighbors on the site. The manual and the three pages it links to.
- **Links to GitHub while the repository is private:** dead for a reader.
- **A logo with a 2:** new artwork; the name in the header says which program it is.
- **The app's screenshots in `docs/images`:** they show real eyes (the sample videos), so they wait for the participants question of #61.

## Not decided

Where movies live; folding `remote.md` and `file-formats.md` into the manual; whether `building.md`, `plugins.md` and `hardware.md` join the site; the client files (`clients/`) as downloads from the site, since the pages tell a reader to copy them and the links to them are plain text while the repository is private; when the repository is public.
