#!/usr/bin/env python3
"""The layers of the core's headers are kept (src/core/include/{interface,engine,internal}, D576, PLUGINS-SPEC 17.4 and 22.2).

    python3 scripts/check-public-headers.py

The interface (what a plugin may include, what the SDK carries and the fingerprint hashes), the engine (what a program that
runs the engine, or a check of a plugin, includes: carried, not hashed) and the core's own (not carried). Fails when
  - an interface header includes a header that is not the interface's (the SDK would not carry it, or it would be left out of
    the fingerprint, and a plugin including the header would not compile);
  - an engine header includes an internal header (the SDK would not carry it);
  - a header is in two folders, or a folder holds a file that is not a header;
  - a source of a plugin's module (plugins/<name>, outside its tests and its tool programs, openiris2-*.cpp; and the
    example, tests/kit/example) includes a header that is not the interface's: an outside plugin could not build it.
The three headers the build generates (outputs.hpp, core_abi.h, build_id.h) are always there. Standard library only.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
INCLUDE = ROOT / "src" / "core" / "include"
GENERATED = {"outputs.hpp", "core_abi.h", "build_id.h"}
INCLUDE_LINE = re.compile(r'^\s*#\s*include\s*[<"]openiris/([^">]+)[">]', re.M)


def main():
    problems = []
    layers = {name: set() for name in ("interface", "engine", "internal")}
    for name in layers:
        folder = INCLUDE / name / "openiris"
        if not folder.is_dir():
            problems.append(f"src/core/include/{name}/openiris is missing")
            continue
        for path in sorted(folder.iterdir()):
            if path.suffix not in (".hpp", ".h"):
                problems.append(f"{path.relative_to(ROOT)} is not a header")
            layers[name].add(path.name)
    for a in layers:
        for b in layers:
            if a < b:
                for name in sorted(layers[a] & layers[b]):
                    problems.append(f"{name} is in {a} and in {b}")
    rules = {"interface": layers["interface"], "engine": layers["interface"] | layers["engine"]}
    for name, allowed in rules.items():
        for header in sorted(layers[name]):
            path = INCLUDE / name / "openiris" / header
            for included in sorted(set(INCLUDE_LINE.findall(path.read_text(encoding="utf-8")))):
                if included not in allowed and included not in GENERATED:
                    where = "internal" if included in layers["internal"] else "a header that is not there"
                    if name == "interface" and included in layers["engine"]:
                        where = "the engine's"
                    problems.append(f"{name}/{header} includes openiris/{included}, which is {where}")
    sources = []
    for folder in sorted((ROOT / "plugins").iterdir()):
        if folder.is_dir():
            sources += [p for p in folder.rglob("*") if p.suffix in (".cpp", ".hpp", ".h")
                        and "tests" not in p.relative_to(folder).parts and not p.name.startswith("openiris2-")]
    sources += [p for p in (ROOT / "tests" / "kit" / "example").rglob("*") if p.suffix in (".cpp", ".hpp", ".h")]
    for path in sources:
        for included in sorted(set(INCLUDE_LINE.findall(path.read_text(encoding="utf-8")))):
            if included not in layers["interface"] and included not in GENERATED:
                problems.append(f"{path.relative_to(ROOT)} includes openiris/{included}, which is not the interface's")
    for line in problems:
        print(line)
    print(f"{len(layers['interface'])} interface, {len(layers['engine'])} engine and {len(layers['internal'])} internal headers, "
          f"{len(sources)} plugin sources checked, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
