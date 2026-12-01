"""MkDocs hook for the website (mkdocs.yml, `hooks:`): two things the pages, written for GitHub and
for the manual's tests, need when they are made into the site. The files themselves are never touched.

1. A code block's marks. A block opens with its language and, for the tests, words after it
   (`python run`, `text output`, `bash run in=recording`). The site keeps the language only.

2. A button into the repository (a line that is only a link to it followed by `{ .md-button }`, such as the home page's
   *Report a bug*) is left out while the repository is private: nothing is there for a reader. It appears when
   `repository_public` is true.

3. A link whose page is on the site and whose target is not. The pages are written for GitHub as
   well: a link is a relative path to a file of the repository. The site publishes only the files
   `exclude_docs` lists, so a link to a spec, a decision, a source file or an issue has nothing to
   lead to there. Each such link is changed as the page is built:

    repository_public: false  the link becomes its text alone (the repository is private: a link
                               into it is dead for a reader)
    repository_public: true    the link points to the file in the repository (GitHub's page for it)

A link to a file that does not exist anywhere is left as it is, so `mkdocs build --strict` fails on
it. A link to a page that is on the site, to a heading, or to another web site is left as it is.
Links in code blocks and code spans are not links.
"""
import logging
import os
import re
from urllib.parse import unquote, urlsplit

log = logging.getLogger("mkdocs.hooks.site")

# [text](target "title"): the text may hold `code` and one level of brackets. Images are not links.
LINK = re.compile(r"(?<!!)\[((?:[^\]\[]|\[[^\]]*\])*)\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
CODE_SPAN = re.compile(r"(`+).+?\1")
FENCE = re.compile(r"^\s*(```|~~~)")
BUTTON = re.compile(r"^\s*\[[^\]]*\]\((\S+?)\)\{[^}]*\.md-button[^}]*\}\s*$")
# ```python run in=recording: the words after the language are the manual's own marks for the tests
# (scripts/manual.py); the site's highlighter does not read them and would show the fence as text.
FENCE_WORDS = re.compile(r"^(\s*(?:```|~~~)[\w+-]+)[ \t]+\S.*$")
SCHEME = re.compile(r"^[a-zA-Z][a-zA-Z0-9+.-]*:")

_count = 0


def on_pre_build(config):
    global _count
    _count = 0


def on_post_build(config):
    public = config.extra.get("repository_public", False)
    log.info("%d link(s) to files that are not on the site %s", _count,
             "point into the repository" if public else "are plain text")


def on_page_markdown(markdown, page, config, files):
    global _count
    docs_dir = os.path.abspath(config.docs_dir)
    repo_dir = os.path.dirname(docs_dir)
    page_dir = os.path.dirname(os.path.abspath(page.file.abs_src_path))
    repo_url = config.extra.get("repository", "").rstrip("/")
    public = config.extra.get("repository_public", False)

    def change(match):
        global _count
        text, target = match.group(1), match.group(2)
        if target.startswith("#"):
            return match.group(0)
        if SCHEME.match(target):                      # another web site; or this repository's
            if repo_url and target.startswith(repo_url + "/") and not public:
                _count += 1
                return text
            return match.group(0)
        parts = urlsplit(target)
        path = os.path.normpath(os.path.join(page_dir, unquote(parts.path)))
        on_site = None                                # excluded files are in `files` too
        if os.path.commonpath([path, docs_dir]) == docs_dir:
            on_site = files.get_file_from_path(os.path.relpath(path, docs_dir).replace(os.sep, "/"))
        if on_site is not None and not on_site.inclusion.is_excluded():
            return match.group(0)                     # on the site: MkDocs resolves it
        if not os.path.exists(path):
            return match.group(0)                     # nowhere: let the strict build say so
        _count += 1
        if not public:
            return text
        kind = "tree" if os.path.isdir(path) else "blob"
        where = os.path.relpath(path, repo_dir).replace(os.sep, "/")
        return "[%s](%s/%s/main/%s%s)" % (text, repo_url, kind, where,
                                         "#" + parts.fragment if parts.fragment else "")

    out, fence = [], None
    for line in markdown.split("\n"):
        m = FENCE.match(line)
        if m:
            if fence is None:                         # an opening fence: keep the language only
                line = FENCE_WORDS.sub(r"\1", line)
            fence = None if fence == m.group(1) else (fence or m.group(1))
            out.append(line)
        elif fence:
            out.append(line)
        elif not public and repo_url and (b := BUTTON.match(line)) and b.group(1).startswith(repo_url + "/"):
            _count += 1                               # a button into the private repository: left out
        else:
            spans = [(s.start(), s.end()) for s in CODE_SPAN.finditer(line)]
            out.append(LINK.sub(
                lambda mt: mt.group(0) if any(a <= mt.start() < b for a, b in spans) else change(mt),
                line))
    return "\n".join(out)
