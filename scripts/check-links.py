#!/usr/bin/env python3
"""Checks the links in the repository's Markdown files: every relative link points to a file or
folder that exists, and every #anchor to a heading that exists (GitHub's rules for heading IDs).
Links to web pages aren't fetched.

    python3 scripts/check-links.py        # from anywhere in the repository; exit 1 if any is broken
"""
import pathlib
import re
import subprocess
import sys
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parent.parent
LINK = re.compile(r"(?<!!)\[(?:[^\]\[]|\[[^\]]*\])*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
IMAGE = re.compile(r"!\[[^\]]*\]\(([^)\s]+)\)")
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")


def slug(heading):
    """The ID GitHub gives a heading: lower case, punctuation removed, spaces as hyphens."""
    h = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", heading)  # a link's text
    h = re.sub(r"<[^>]+>", "", h).replace("`", "").strip().lower()
    h = re.sub(r"[^\w\- ]", "", h)
    return h.replace(" ", "-")


def lines_outside_code(text):
    """(line number, line) for each line that isn't in a code block."""
    fence = None
    for number, line in enumerate(text.splitlines(), 1):
        m = re.match(r"^\s*(```|~~~)", line)
        if m:
            fence = None if fence == m.group(1) else (fence or m.group(1))
            continue
        if fence is None:
            yield number, line


_anchors = {}


def anchors(path):
    if path not in _anchors:
        seen = {}
        ids = set()
        for _, line in lines_outside_code(path.read_text(encoding="utf-8")):
            m = HEADING.match(line)
            if not m:
                continue
            base = slug(m.group(2))
            n = seen.get(base, 0)
            seen[base] = n + 1
            ids.add(base if n == 0 else f"{base}-{n}")
        _anchors[path] = ids
    return _anchors[path]


def main():
    files = subprocess.run(["git", "ls-files", "*.md"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split()
    broken = 0
    checked = 0
    for name in files:
        md = ROOT / name
        if not md.exists():
            continue
        for number, line in lines_outside_code(md.read_text(encoding="utf-8")):
            line = re.sub(r"`[^`]*`", "", line)  # links in inline code aren't links
            for target in LINK.findall(line) + IMAGE.findall(line):
                if re.match(r"^[a-z]+:", target):  # https:, mailto:
                    continue
                checked += 1
                path_part, _, anchor = target.partition("#")
                path_part = urllib.parse.unquote(path_part)
                dest = (md.parent / path_part).resolve() if path_part else md
                problem = None
                if not dest.exists():
                    problem = "no such file"
                elif anchor and dest.suffix == ".md" and anchor not in anchors(dest):
                    problem = f"no heading #{anchor}"
                if problem:
                    broken += 1
                    print(f"{name}:{number}: {target}: {problem}")
    print(f"{checked} links checked in {len(files)} files, {broken} broken")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
