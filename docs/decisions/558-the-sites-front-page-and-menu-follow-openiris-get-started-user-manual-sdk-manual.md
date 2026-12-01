# D558. The site's front page and menu follow OpenIris's: Get started, User manual, SDK manual, Report a bug

- **Date:** 2026-11-30
- **Who:** the PI: "the main buttons right now are too specific, the OpenIris site was better"; "plugin development could be developer manual or sdk"; "report a bug will point to the public github when available"; "installation instructions should be included, with placeholders for the links for the packages for each system, windows and macos"
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Follows:** [D555](555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md) (the website), [D557](557-the-user-manual-is-two-guides-recording-and-profiles.md) (the two guides)

## The decision

1. **The home page's buttons are OpenIris's four, general:** *Get started*, *User manual*, *Write a plugin* and *Report a bug*, in place of buttons to single pages. They lead to the Get started page, the user manual's front page, the SDK manual's front page and the repository's issues.
2. **Report a bug waits for the public repository.** The button is on the page from now; while the repository is private the site leaves out a button into it (`scripts/site_hooks.py`), and it appears when `repository_public` is set to true in `mkdocs.yml`, with the repository's links.
3. **The menu has three parts and the reference:** *User manual* (its front page, *Get started*, the *Recording guide*, the *Profile guide* and *Scripts and data*), *SDK manual* and *Reference*. The third part is called the **SDK manual**, not plugin development (the PI's choice between that and developer manual), as the plan and [#100](https://github.com/ocular-motor-lab/OpenIris2/issues/100) call it. Its front page opens with what a plugin is, the version policy, the license and what is coming; the author's guide follows with the first release.
4. **Get started installs it:** instructions for macOS (the zip, *Open Anyway* or clearing the quarantine, the wait of the first launch, camera access) and Windows (the zip, `openiris2.exe`, the log), with **placeholders for the two packages' download links**, to be filled when the first release has them; what a camera needs beyond the package (Teledyne's Spinnaker SDK, Varjo's DLL); and a first run with no camera. Linux is not built yet and says so.

## Not decided

The packages' links and file names; the SDK manual's pages; the Windows package's first test on a clean computer; when the repository is public.
