#!/usr/bin/env python3
"""The plugin interface's header list is kept (src/core/include/public_headers.txt, PLUGINS-SPEC 17.4 and 22.2).

    python3 scripts/check-public-headers.py

Fails when
  - the list names a header that is not in src/core/include/openiris, or names one twice;
  - a listed header includes a core header that is not listed (the SDK would not carry it, and a plugin
    including the listed one would not compile);
  - a source of a plugin of this repository (plugins/<name>, outside its tests; tests/kit/example) includes
    a core header that is not listed (an outside plugin could not build it).
The three headers the build generates (outputs.hpp, core_abi.h, build_id.h) are always there. Standard library only.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
INCLUDE = ROOT / "src" / "core" / "include"
GENERATED = {"outputs.hpp", "core_abi.h", "build_id.h"}
INCLUDE_LINE = re.compile(r'^\s*#\s*include\s*[<"]openiris/([^">]+)[">]', re.M)


def listed():
    names = re.findall(r"(?m)^([A-Za-z0-9_]+\.(?:hpp|h))\b", (INCLUDE / "public_headers.txt").read_text(encoding="utf-8"))
    return names


def main():
    problems = []
    names = listed()
    public = set(names)
    for name in sorted(public):
        if names.count(name) > 1:
            problems.append(f"public_headers.txt names {name} twice")
        if not (INCLUDE / "openiris" / name).is_file():
            problems.append(f"public_headers.txt names {name}, which is not in src/core/include/openiris")
    allowed = public | GENERATED
    for name in sorted(public):
        path = INCLUDE / "openiris" / name
        if not path.is_file():
            continue
        for included in sorted(set(INCLUDE_LINE.findall(path.read_text(encoding="utf-8")))):
            if included not in allowed:
                problems.append(f"{name} is public and includes openiris/{included}, which is not: list it, or stop including it")
    sources = []
    for folder in sorted((ROOT / "plugins").iterdir()):
        if folder.is_dir():
            sources += [p for p in folder.rglob("*") if p.suffix in (".cpp", ".hpp", ".h") and "tests" not in p.relative_to(folder).parts]
    sources += [p for p in (ROOT / "tests" / "kit" / "example").rglob("*") if p.suffix in (".cpp", ".hpp", ".h")]
    for path in sources:
        for included in sorted(set(INCLUDE_LINE.findall(path.read_text(encoding="utf-8")))):
            if included not in allowed:
                problems.append(f"{path.relative_to(ROOT)} includes openiris/{included}, which is not a public header")
    for line in problems:
        print(line)
    print(f"{len(public)} public headers, {len(sources)} plugin sources checked, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
