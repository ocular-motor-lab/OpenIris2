# D559. The website does not talk about promises: what the reference lists is what is promised

- **Date:** 2026-11-30
- **Who:** the PI: "the promised language should not be on the website. It's weird. If it is in the reference it is promised, no need to say that"
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Revises:** [D555](555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md) (point 2: what is public), [D557](557-the-user-manual-is-two-guides-recording-and-profiles.md) (the pages' *what is promised* boxes)

## The decision

1. **No page of the manual has a *What is promised* box,** and none labels its facts *stable*, *changing* or *promised*. What the reference lists (the commands and settings the engine declares for scripts, generated from the engine) is what scripts and recordings can rely on, and a listing is the promise: the pages do not say so.
2. **The ledger,** [interfaces.md](../interfaces.md), stays in the repository as the internal list of what is promised and is **not on the website:** it leaves the list in `mkdocs.yml`, the menu and the workflow's paths. Nothing on the site links to it.
3. **The reference's introductions** say what the list is (the scripts' API; the settings to put in a profile or a script), not what a later version will do. The settings page is called *Settings*, no longer *The stable settings*.
4. **The SDK manual's version policy stays,** in plain words: the C++ interface changes between versions and a plugin is rebuilt for each, and what a plugin declares as data is kept compatible once the reference lists it.
5. **The facts stay, in other words,** where a reference page needs them: the recording folder's table has no *Promise* column; the file formats page says *what to rely on* and *not to rely on*; the script page's last section is *The reference, and the rest*.
6. The manual's page rule 6 (a page about an interface opens with a *What is promised* box) is replaced: a page does not talk about promises.

## Considered and not taken

- **Hiding the boxes on the site only,** by the site's hook, and keeping them on GitHub: the pages have one text, and the boxes were written for the site's readers.

## Not decided

Whether the reference shows a mark for each command and setting; the generated reference of outputs and components, when they are promised.
