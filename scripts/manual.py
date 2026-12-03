#!/usr/bin/env python3
"""The manual's tools (docs/manual/README.md says what each is for).

    python3 scripts/manual.py generate [--check]   write the reference pages from the engine's own
                                                   declarations; --check only compares them
    python3 scripts/manual.py check                the pages against the code: the reference is
                                                   current, the names in the text exist, the page
                                                   rules hold, the links lead somewhere
    python3 scripts/manual.py examples [PAGE ...]  run the examples of the pages (all by default); a MATLAB
                                                   example runs where MATLAB is installed, else it is reported
    python3 scripts/manual.py media [NAME ...]     make the media from their recipes; --stale lists
                                                   what the code has moved on from, --check the rules

Each needs an engine, which it starts itself: --serve PATH (default build/bin/openiris2-serve). The
engine gets a home folder of its own, so it reads and writes nothing of the person's: no profiles,
no recordings in their folders, no plugin switches. A media recipe that shows the app's own screens
(`# runs: app`) is run with the app instead: --app PATH (default the one in build/bin).

Standard library only. Exit status 1 when something fails.
"""
import argparse
import ast
import difflib
import glob
import importlib.util
import json
import os
import pathlib
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading

ROOT = pathlib.Path(__file__).resolve().parent.parent
MANUAL = ROOT / "docs" / "manual"
CLIENT_DIR = ROOT / "clients" / "python"
DEFAULT_SERVE = ROOT / "build" / "bin" / "openiris2-serve"
DEFAULT_APP = (ROOT / "build" / "bin" / "OpenIris2.app" / "Contents" / "MacOS" / "OpenIris2" if sys.platform == "darwin"
               else ROOT / "build" / "bin" / ("openiris2.exe" if sys.platform == "win32" else "openiris2"))
DEFAULT_PORT = "9010"  # what the pages say; the examples run on another one (see run_block)

sys.path.insert(0, str(CLIENT_DIR))
from openiris2 import OpenIris  # noqa: E402  (the Python client, standard library only)


# ---------------------------------------------------------------------------------------------
# An engine of our own
# ---------------------------------------------------------------------------------------------

def find_matlab():
    """The MATLAB program, or None: the one the environment variable MATLAB names, on the PATH, or where MATLAB installs itself
    (the newest version there)."""
    for candidate in (os.environ.get("MATLAB"), shutil.which("matlab")):
        if candidate and pathlib.Path(candidate).exists():
            return candidate
    patterns = ["/Applications/MATLAB_R*.app/bin/matlab", "/usr/local/MATLAB/R*/bin/matlab",
                "C:/Program Files/MATLAB/R*/bin/matlab.exe"]
    found = sorted(path for pattern in patterns for path in glob.glob(pattern))
    return found[-1] if found else None


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Engine:
    """`openiris2-serve` on a free port, in a home folder of its own. `.shm` says whether it got the
    shared-memory channel (not while another OpenIris 2 on this computer holds the name)."""

    def __init__(self, serve, args=()):
        self.serve = pathlib.Path(serve)
        self.args = [str(a) for a in args]  # more of openiris2-serve's arguments: --shm NAME, --profile NAME
        if not self.serve.exists():
            raise SystemExit(f"no engine at {self.serve}: build it, or say where it is with --serve")

    def __enter__(self):
        self.home = pathlib.Path(tempfile.mkdtemp(prefix="oi-manual-"))
        self.env = dict(os.environ, HOME=str(self.home), USERPROFILE=str(self.home),
                        XDG_DATA_HOME=str(self.home / ".local" / "share"), LOCALAPPDATA=str(self.home / "AppData"),
                        PYTHONPATH=str(CLIENT_DIR))
        self.port = free_port()
        self.err = open(self.home / "engine.err", "w")
        self.proc = subprocess.Popen([str(self.serve), "--port", str(self.port), *self.args], env=self.env,
                                     stdout=subprocess.PIPE, stderr=self.err, text=True)
        watchdog = threading.Timer(60, self.proc.kill)
        watchdog.start()
        line = self.proc.stdout.readline()
        watchdog.cancel()
        if not line.startswith("OpenIris 2:"):
            self.__exit__()
            raise SystemExit(f"the engine did not start: {line.strip()!r}")
        self.line = line  # what it says it listens on
        self.shm = "Shared memory openiris2_samples" in line and "unavailable" not in line
        self.recordings = self.home / "OpenIris2"  # recording.folder's default, in this home
        return self

    def client(self):
        return OpenIris("127.0.0.1", self.port)

    def __exit__(self, *exc):
        self.proc.terminate()
        try:
            self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        self.proc.stdout.close()
        self.err.close()
        shutil.rmtree(self.home, ignore_errors=True)


# ---------------------------------------------------------------------------------------------
# Pages
# ---------------------------------------------------------------------------------------------

def rel(path):
    return str(pathlib.Path(path).resolve().relative_to(ROOT))


def pages():
    """The hand-written and generated pages, not the README (the proposal and the table of contents)."""
    return sorted(p for p in MANUAL.rglob("*.md") if p != MANUAL / "README.md")


class Block:
    def __init__(self, page, line, info, lines):
        self.page, self.line, self.lines = page, line, lines
        words = info.split()
        self.language = words[0] if words else ""
        self.words = words[1:]
        self.run = "run" in self.words
        self.output = "output" in self.words
        self.options = dict(w.split("=", 1) for w in self.words if "=" in w)

    @property
    def text(self):
        return "\n".join(self.lines) + "\n"


def blocks_of(path):
    """The fenced code blocks of a page, in order."""
    out, fence, info, start, lines = [], None, "", 0, []
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        m = re.match(r"^(`{3,})(.*)$", line)
        if fence is None and m:
            fence, info, start, lines = m.group(1), m.group(2).strip(), number, []
        elif fence is not None and line.startswith(fence) and not line[len(fence):].strip():
            out.append(Block(path, start, info, lines))
            fence = None
        elif fence is not None:
            lines.append(line)
    if fence is not None:
        raise SystemExit(f"{rel(path)}:{start}: a code block that is never closed")
    return out


def prose_of(path):
    """The page's lines outside code blocks, with their numbers."""
    fence = None
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        m = re.match(r"^(`{3,})", line)
        if fence is None and m:
            fence = m.group(1)
        elif fence is not None and line.startswith(fence):
            fence = None
        elif fence is None:
            yield number, line


# ---------------------------------------------------------------------------------------------
# The reference pages: made from what the engine says about itself
# ---------------------------------------------------------------------------------------------

GENERATED = "<!-- Generated by scripts/manual.py from the engine's declarations: do not edit. " \
            "`python3 scripts/manual.py generate` writes it again. -->"
STATE_ORDER = ["idle", "starting", "tracking", "recording", "calibrating", "stopping", "error"]
ALL_STATES = set(STATE_ORDER)


def states_text(allowed):
    states = {s.strip() for s in allowed.split(",")}
    return "any state" if states == ALL_STATES else ", ".join(s for s in STATE_ORDER if s in states)


def cell(text):
    return str(text).replace("|", "\\|").replace("\n", " ")


def reference_commands(oi):
    commands = sorted((c for c in oi.commands() if c["mark"] == "stable"), key=lambda c: c["name"])
    out = [GENERATED, "", "# The commands of the scripts' API", "",
           f"These {len(commands)} commands are the scripts' API. The app uses others, which `remote.commands` lists "
           "too. [Script the engine](../user/script-the-engine.md) says how to call these.", "",
           "Each entry is what the engine says about the command (`remote.commands`): where it is allowed, whether "
           "it is a query (asked without parameters it changes nothing), and its help. "
           "A command refused in the wrong state answers with error `-32000` and says why.", ""]
    for c in commands:
        out += [f"## `{c['name']}`", "",
                f"**Allowed while:** {states_text(c['allowed'])}. **{'A query' if c['query'] else 'Changes something'}.**", "",
                c["help"].strip(), ""]
    return "\n".join(out).rstrip() + "\n"


LIVE = {"idle": "only while idle (nothing running)", "tracking": "while idle or tracking, not while recording",
        "recording": "at any time"}


def reference_settings(oi, home):
    entries = [e for e in oi.call("settings.describe")["settings"] if e["mark"] == "stable"]
    entries.sort(key=lambda e: e["path"])

    def shown(v):
        if isinstance(v, str) and v.startswith(str(home)):
            v = "~" + v[len(str(home)):]  # this computer's home folder, as the person would see theirs
        return "`" + json.dumps(v) + "`" if not isinstance(v, str) else (f'`"{v}"`' if v == "" else f"`{v}`")

    out = [GENERATED, "", "# Settings", "",
           f"These {len(entries)} settings are the ones to put in a profile or a script. Set and read them with "
           "`settings.set` and `settings.get` ([Script the engine](../user/script-the-engine.md)); "
           "`settings.describe` lists every setting the engine has.", "",
           "| Setting | Type | Units | Default | Can change | What it does |",
           "|---|---|---|---|---|---|"]
    for e in entries:
        rng = f" Range {e['range'][0]:.10g} to {e['range'][1]:.10g}." if "range" in e else ""
        out.append(f"| `{e['path']}` | {e['type']} | {e['units'] or '–'} | {shown(e['default'])} | "
                   f"{LIVE.get(e['live'], e['live'])} | {cell(e['help'])}{rng} |")
    return "\n".join(out) + "\n", entries


def reference_pages(engine):
    with engine.client() as oi:
        settings_text, _ = reference_settings(oi, engine.home)
        return {MANUAL / "reference" / "commands.md": reference_commands(oi),
                MANUAL / "reference" / "settings.md": settings_text}


def generate(engine, check):
    bad = 0
    for path, text in reference_pages(engine).items():
        old = path.read_text(encoding="utf-8") if path.exists() else ""
        if old == text:
            print(f"{rel(path)}: current")
            continue
        if check:
            bad += 1
            print(f"{rel(path)}: not current (the engine says something else); `python3 scripts/manual.py generate`")
            for line in list(difflib.unified_diff(old.splitlines(), text.splitlines(), "committed", "engine", lineterm=""))[:30]:
                print("   ", line)
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
            print(f"{rel(path)}: written")
    return bad


# ---------------------------------------------------------------------------------------------
# check: the pages against the code
# ---------------------------------------------------------------------------------------------

# Words in backticks that look like a command or a setting (a.b or a.b.c, lower case): they must
# exist. Output IDs (oi/pupil/center) must be an output of the engine. What is neither is not checked.
NAME = re.compile(r"^[a-z][a-z0-9_]*(\.[a-z0-9_]+)+$")
REMOTE_ONLY = {"remote.hello", "remote.subscribe", "remote.udp", "remote.commands"}
# Looks like a name, is a file or a Python call, not a command.
NOT_NAMES = re.compile(r"\.(py|m|h|md|json|tsv|jsonl|avi|oivid|mkv|mp4|txt|cpp|hpp|so|dylib|dll|lib)$")


def known_names(oi):
    commands = {c["name"] for c in oi.commands()} | REMOTE_ONLY
    settings = set()
    for e in oi.call("settings.describe")["settings"]:
        settings.add(e["path"])
        if e.get("base"):
            settings.add(e["base"])
        parts = e["path"].rsplit(".", 1)
        if parts[-1] in ("left", "right"):  # a per-eye setting's base path sets both eyes
            settings.add(parts[0])
    return commands, settings


def check_names(oi, path):
    commands, settings = known_names(oi)
    first = {n.split(".")[0] for n in commands | settings}
    outputs = {d["id"] for d in oi.call("outputs.describe")["definitions"]}
    bad = []
    for number, line in prose_of(path):
        for token in re.findall(r"`([^`\n]+)`", line):
            if NAME.match(token) and not NOT_NAMES.search(token) and token.split(".")[0] in first:
                if token not in commands and token not in settings:
                    # A prefix of settings (pipeline.pupil) names a group: fine.
                    if not any(s.startswith(token + ".") for s in settings):
                        bad.append((number, f"`{token}` is neither a command nor a setting of the engine"))
            elif re.match(r"^oi/[a-z0-9_/]+$", token) and token not in outputs:
                if not any(o.startswith(token + "/") for o in outputs):
                    bad.append((number, f"`{token}` is not an output of the engine"))
    return bad


def check_rules(path):
    """What every page keeps, so a site generator and the app's help can both read it."""
    bad = []
    text = path.read_text(encoding="utf-8")
    lines = text.splitlines()
    headings = [(n, l) for n, l in prose_of(path) if re.match(r"^#{1,6} ", l)]
    if sum(1 for _, l in headings if l.startswith("# ")) != 1:
        bad.append((1, "a page has exactly one # title"))
    if not lines or not (lines[0].startswith("# ") or (lines[0] == GENERATED and lines[2].startswith("# "))):
        bad.append((1, "a page starts with its title (a generated one, with the comment first)"))
    for number, line in prose_of(path):
        if re.search(r"<(?!!--)[a-zA-Z/]", line) and not re.search(r"`[^`]*<[^`]*`", line) and "<http" not in line:
            if re.search(r"</?(div|span|br|img|a|table|details|summary|p|b|i|sup|sub|center|font)\b", line):
                bad.append((number, "raw HTML: plain markdown only"))
        for alt, target in re.findall(r"!\[([^\]]*)\]\(([^)\s]+)\)", line):
            if not alt.strip():
                bad.append((number, f"the image {target} has no alt text"))
    known_languages = {"python", "bash", "matlab", "c", "text", "json", "cmake", "cpp", "powershell", "tsv", "jsonl"}
    for b in blocks_of(path):
        if b.language not in known_languages:
            bad.append((b.line, f"a code block says its language: {sorted(known_languages)}"))
        unknown = [w for w in b.words if w not in ("run", "output") and not w.startswith(("in=", "from="))]
        if unknown:
            bad.append((b.line, f"unknown word(s) {unknown} after the language: run, output, in=recording"))
        if b.output and b.language != "text":
            bad.append((b.line, "an output block is `text output`"))
    return bad


# A line of an excerpt that says lines were left out; what stands between two of them is found in order.
GAP = re.compile(r"^\s*(//|#)?\s*…\s*$")


def excerpt_problem(lines, file_lines):
    """Why the block's lines are not an excerpt of the file's, or None. The block's lines are in the file in order and
    unchanged, each run between gaps on consecutive lines, the whole at the file's own indentation or at less (a block
    taken from inside a class says the same lines with the class's indent removed from all of them)."""
    runs, run = [], []
    for line in lines:
        if GAP.match(line):
            if run:
                runs.append(run)
            run = []
        elif line.strip() or run:
            run.append(line.rstrip())
    if run:
        runs.append(run)
    while runs and not any(l.strip() for l in runs[-1]):
        runs.pop()
    if not runs:
        return "the block is empty"
    where = 0
    for run in runs:
        found = None
        for start in range(where, len(file_lines) - len(run) + 1):
            first = file_lines[start]
            if first.strip() != run[0].strip():
                continue
            cut = (len(first) - len(first.lstrip())) - (len(run[0]) - len(run[0].lstrip()))
            if cut < 0:
                continue
            ok = True
            for want, have in zip(run, file_lines[start:start + len(run)]):
                if want.strip() == "":
                    ok = ok and have.strip() == ""
                else:
                    ok = ok and have.startswith(" " * cut) and have[cut:] == want
                if not ok:
                    break
            if ok:
                found = start
                break
        if found is None:
            return f"these lines are not in the file, in this order and unchanged: {run[0].strip()[:70]!r} …"
        where = found + len(run)
    return None


def check_the_excerpt_check():
    """The rules above keep their promises (a page's code is the plugin's): what the file says passes, and a changed, dropped,
    reordered or invented line does not."""
    file = ["namespace n {", "class A {", " public:", "  void f() {", "    one();", "    two();", "    three();", "  }", "};", "}"]
    cases = [
        (["void f() {", "  one();", "  two();", "  three();", "}"], True),       # the file's lines, the class's indent taken off
        (["void f() {", "  one();", "  // …", "  three();", "}"], True),         # lines left out, said so
        (["void f() {", "  one();", "  three();", "}"], False),                  # a line dropped without saying
        (["void f() {", "  one();", "  two(1);", "}"], False),                   # a line changed
        (["  two();", "  // …", "  one();"], False),                             # out of order
        (["void g() {", "  one();"], False),                                      # invented
        (["    one();"], True),                                                    # at the file's own indent
        (["one();", "  two();"], False),                                          # a block's lines keep their relative indent
    ]
    bad = []
    for lines, want in cases:
        if (excerpt_problem(lines, file) is None) != want:
            bad.append(f"the excerpt check {'refused' if want else 'accepted'} {lines}")
    return bad


def check_excerpts(path):
    """The code of an SDK page is the example plugin's, not typed in: a `cpp`, `cmake` or `json` block says the file it is
    from (`from=tests/kit/example/plugin.cpp`) and its lines are in that file, unchanged. Other pages may say `from=` too."""
    bad = []
    in_sdk = path.parent == MANUAL / "sdk"
    for b in blocks_of(path):
        source = b.options.get("from")
        if source is None:
            if in_sdk and b.language in ("cpp", "cmake", "json") and not b.run:
                bad.append((b.line, f"a {b.language} block of the SDK manual is an excerpt of a file: from=<file in the repository>"))
            continue
        file = ROOT / source
        if not file.is_file():
            bad.append((b.line, f"from={source}: no such file"))
            continue
        problem = excerpt_problem(b.lines, file.read_text(encoding="utf-8").splitlines())
        if problem:
            bad.append((b.line, f"not an excerpt of {source}: {problem}"))
    return bad


def check_links():
    """Every link and image of every page, README included, leads to a file and to a heading that exists.
    scripts/check-links.py does it for the files git lists; this does it for these even before they are added."""
    spec = importlib.util.spec_from_file_location("check_links", ROOT / "scripts" / "check-links.py")
    cl = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cl)
    bad = []
    for md in pages() + [MANUAL / "README.md"]:
        for number, line in cl.lines_outside_code(md.read_text(encoding="utf-8")):
            line = re.sub(r"`[^`]*`", "", line)  # links in inline code are not links
            for target in cl.LINK.findall(line) + cl.IMAGE.findall(line):
                if re.match(r"^[a-z]+:", target):
                    continue
                path_part, _, anchor = target.partition("#")
                dest = (md.parent / path_part).resolve() if path_part else md
                if not dest.exists():
                    bad.append(f"{rel(md)}:{number}: {target}: no such file")
                elif anchor and dest.suffix == ".md" and anchor not in cl.anchors(dest):
                    bad.append(f"{rel(md)}:{number}: {target}: no heading #{anchor}")
    return bad


def check(engine):
    problems = 0
    for line in check_the_excerpt_check():
        problems += 1
        print(f"scripts/manual.py: {line}")
    problems += generate(engine, check=True)
    with engine.client() as oi:
        for page in pages():
            found = [(n, m) for n, m in check_rules(page) + check_names(oi, page) + check_excerpts(page)]
            for number, message in sorted(found):
                problems += 1
                print(f"{rel(page)}:{number}: {message}")
    for line in check_links():
        problems += 1
        print(line)
    print(f"{len(pages())} pages checked, {problems} problem(s)")
    return problems


# ---------------------------------------------------------------------------------------------
# examples: a block marked `run` is run; a `text output` block after it is compared
# ---------------------------------------------------------------------------------------------

def newest_recording(engine):
    found = [p.parent for p in engine.recordings.glob("*/*_samples.tsv")]
    return max(found, key=lambda p: p.stat().st_mtime) if found else None


def matches(expected, got):
    """Line by line; `…` in an expected line stands for anything."""
    if len(expected) != len(got):
        return False
    return all(re.fullmatch(".*".join(re.escape(part) for part in e.split("…")), g) for e, g in zip(expected, got))


def third_party_imports(source):
    """The modules a Python example imports that are neither the standard library nor the client."""
    try:
        tree = ast.parse(source)
    except SyntaxError:
        return []
    names = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            names.update(a.name.split(".")[0] for a in node.names)
        elif isinstance(node, ast.ImportFrom) and node.module and node.level == 0:
            names.add(node.module.split(".")[0])
    return sorted(n for n in names if n not in getattr(sys, "stdlib_module_names", ()) and n != "openiris2")


def run_block(engine, block, scratch):
    """Runs one block in its own process. Returns (ok, stdout, message)."""
    source = block.text.replace(DEFAULT_PORT, str(engine.port))  # the pages say 9010; the test has its own port
    cwd = scratch
    if block.options.get("in") == "recording":
        cwd = newest_recording(engine)
        if cwd is None:
            return False, "", "in=recording, but no earlier example made a recording"
    env = dict(engine.env, PATH=f"{engine.serve.parent}{os.pathsep}{os.environ.get('PATH', '')}")
    if block.language == "python":
        missing = [m for m in third_party_imports(source) if importlib.util.find_spec(m) is None]
        if missing:
            return None, "", f"not run: {', '.join(missing)} is not installed here"
        if "SharedMemorySamples" in source and not engine.shm:
            return None, "", "not run: this engine has no shared memory (another OpenIris 2 holds the name)"
        file = scratch / f"example_{block.line}.py"
        # The client connects to port 9010 unless told otherwise, as in the page; here, to the test's engine.
        patch = f'import openiris2 as _oi; _oi.OpenIris.__init__.__defaults__ = ("127.0.0.1", {engine.port}, 10.0)\n'
        file.write_text(patch + source, encoding="utf-8")
        command = [sys.executable, str(file)]
    elif block.language == "bash":
        needed = {w for text in block.lines for w in re.findall(r"(?:^|\|\s*|&&\s*)(jq|ffmpeg|nc)\b", text)}
        missing = [t for t in needed if not shutil.which(t)]
        if missing:
            return None, "", f"not run: {', '.join(missing)} is not installed here"
        command = ["bash", "-c", "set -e -o pipefail\n" + source]
    elif block.language == "c":
        if not engine.shm:
            return None, "", "not run: this engine has no shared memory (another OpenIris 2 holds the name)"
        compiler = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not compiler:
            return None, "", "not run: no C compiler"
        file = scratch / f"example_{block.line}.c"
        file.write_text(source, encoding="utf-8")
        exe = scratch / f"example_{block.line}"
        built = subprocess.run([compiler, "-std=c99", "-Wall", "-Werror", "-I", str(ROOT / "clients" / "c"), "-o", str(exe),
                                str(file), "-lm"], capture_output=True, text=True)
        if built.returncode:
            return False, "", "does not compile:\n" + built.stderr
        command = [str(exe)]
    elif block.language == "matlab":
        matlab = find_matlab()
        if not matlab:
            return None, "", "not run: MATLAB is not installed here"
        file = scratch / f"example_{block.line}.m"
        file.write_text(source, encoding="utf-8")
        client = ROOT / "clients" / "matlab"
        # The client on the path; where Psychtoolbox is not installed, its stand-ins too (they draw nothing).
        setup = f"addpath('{client}'); if isempty(which('Screen')), addpath('{client / 'test' / 'fake_psychtoolbox'}'); end; "
        command = [matlab, "-batch", setup + f"run('{file}')"]
    else:
        return None, "", f"not run: no way to run {block.language} here"
    try:
        done = subprocess.run(command, cwd=cwd, env=env, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return False, "", "took more than 120 s"
    if done.returncode:
        return False, done.stdout, f"exit {done.returncode}\n{done.stderr.strip()}"
    return True, done.stdout, ""


def examples(serve, selected):
    chosen = [p for p in pages() if not selected or any(p.stem == s or rel(p) == s for s in selected)]
    failed = ran = skipped = unrun = 0
    for page in chosen:
        blocks = blocks_of(page)
        if not any(b.run for b in blocks):
            continue
        with Engine(serve) as engine, tempfile.TemporaryDirectory(prefix="oi-example-") as scratch:
            scratch = pathlib.Path(scratch)
            for i, b in enumerate(blocks):
                where = f"{rel(page)}:{b.line}"
                if b.output:
                    continue
                if not b.run:
                    if b.language in ("python", "bash", "c", "matlab", "powershell"):
                        unrun += 1
                    continue
                ok, out, message = run_block(engine, b, scratch)
                if ok is None:
                    skipped += 1
                    print(f"{where}: {message}")
                    continue
                if ok and i + 1 < len(blocks) and blocks[i + 1].output:
                    want = [text.rstrip() for text in blocks[i + 1].lines]
                    got = [text.rstrip() for text in out.rstrip("\n").splitlines()]
                    if not matches(want, got):
                        ok, message = False, "the output the page shows is not what it prints:\n" + \
                            "\n".join(f"   page: {w}" for w in want) + "\n" + "\n".join(f"   ran:  {g}" for g in got)
                if ok:
                    ran += 1
                    print(f"{where}: ok")
                else:
                    failed += 1
                    print(f"{where}: FAILED {message}")
    print(f"{ran} examples ran, {failed} failed, {skipped} could not run here, {unrun} shown and not run "
          "(not marked `run` in the page)")
    return failed


# ---------------------------------------------------------------------------------------------
# media: made from recipes, kept small, flagged when the code has moved on
# ---------------------------------------------------------------------------------------------

MEDIA = MANUAL / "media"
MANIFEST = MEDIA / "manifest.tsv"
LIMIT_FILE = 1_000_000  # bytes: one file in the repository
LIMIT_ALL = 10_000_000  # bytes: all the media in it
COLUMNS = ["name", "file", "recipe", "made_at", "depends", "people"]  # people: whose eyes are in it
SYNTHETIC = "synthetic eyes"


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True).stdout.strip()


def read_manifest():
    if not MANIFEST.exists():
        return []
    rows = [text.split("\t") for text in MANIFEST.read_text(encoding="utf-8").splitlines() if text.strip()]
    return [{"people": SYNTHETIC, **dict(zip(COLUMNS, r))} for r in rows[1:]]


def write_manifest(rows):
    lines = ["\t".join(COLUMNS)] + ["\t".join(r[c] for c in COLUMNS) for r in sorted(rows, key=lambda r: r["name"])]
    MANIFEST.write_text("\n".join(lines) + "\n", encoding="utf-8")


def media_check():
    """The rules: every file has a recipe and a row, every row a file, the sizes stay in bounds."""
    problems, rows = [], read_manifest()
    files = {p.name: p for p in MEDIA.glob("*") if p.suffix in (".gif", ".png", ".svg", ".jpg", ".mp4")}
    for r in rows:
        if r["file"] not in files:
            problems.append(f"{r['name']}: the manifest names {r['file']}, which is not in docs/manual/media")
        if not (MEDIA / r["recipe"]).exists():
            problems.append(f"{r['name']}: no recipe {r['recipe']}")
    for name, p in files.items():
        if name not in {r["file"] for r in rows}:
            problems.append(f"{name}: in docs/manual/media with no row in manifest.tsv (a recipe makes it, `media` records it)")
        if p.stat().st_size > LIMIT_FILE:
            problems.append(f"{name}: {p.stat().st_size:,} bytes; a file in the repository is at most {LIMIT_FILE:,} "
                            "(a longer one is kept outside it, README.md says where)")
    total = sum(p.stat().st_size for p in files.values())
    if total > LIMIT_ALL:
        problems.append(f"the media are {total:,} bytes; at most {LIMIT_ALL:,} in the repository")
    for page in pages():
        for number, line in prose_of(page):
            for target in re.findall(r"!\[[^\]]*\]\(([^)\s]+)\)", line):
                if "media/" in target and pathlib.PurePosixPath(target).name not in files:
                    problems.append(f"{rel(page)}:{number}: the image {target} is not in docs/manual/media")
    return problems


def media_stale():
    """Media whose recipe or a path it depends on has a commit since the one it was made at."""
    stale = []
    for r in read_manifest():
        paths = [r["recipe"] and f"docs/manual/media/{r['recipe']}"] + [p.strip() for p in r["depends"].split(",") if p.strip()]
        log = git("log", "--oneline", f"{r['made_at']}..HEAD", "--", *paths)
        if log:
            stale.append((r["name"], len(log.splitlines())))
    return stale


def media_make(serve, app, names):
    """Runs each recipe: `python3 recipe.py ENGINE_PORT OUT_FILE`, with an engine of its own; a recipe
    that says `# runs: app` is given the app's program instead of a port and starts it itself. A recipe
    that makes several files (`# makes: a.png, b.png`) is given the media folder, and each file is a row."""
    recipes = sorted(MEDIA.glob("*.py"))
    rows = {r["name"]: r for r in read_manifest()}
    for recipe in recipes:
        name = recipe.stem
        if names and name not in names:
            continue
        meta = {}
        for text in recipe.read_text(encoding="utf-8").splitlines()[:12]:
            m = re.match(r"^# (makes|depends|runs|people): (.*)$", text)
            if m:
                meta[m.group(1)] = m.group(2).strip()
        if "makes" not in meta:
            print(f"{recipe.name}: no `# makes: FILE` line in its first lines")
            return 1
        files = [f.strip() for f in meta["makes"].split(",")]
        out = MEDIA / files[0] if len(files) == 1 else MEDIA
        if meta.get("runs") == "app":
            if not pathlib.Path(app).exists():
                print(f"{recipe.name}: no app at {app}: build it, or say where it is with --app")
                return 1
            done = subprocess.run([sys.executable, str(recipe), str(app), str(out)])
        else:
            with Engine(serve) as engine:
                done = subprocess.run([sys.executable, str(recipe), str(engine.port), str(out)], env=engine.env)
        if done.returncode:
            print(f"{recipe.name}: failed")
            return 1
        for file in files:
            row_name = name if len(files) == 1 else pathlib.PurePosixPath(file).stem
            rows[row_name] = {"name": row_name, "file": file, "recipe": recipe.name,
                              "made_at": git("rev-parse", "--short", "HEAD"), "depends": meta.get("depends", ""),
                              "people": meta.get("people", SYNTHETIC)}
            print(f"{rel(MEDIA / file)}: {(MEDIA / file).stat().st_size:,} bytes")
    write_manifest(list(rows.values()))
    return 0


# ---------------------------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["generate", "check", "examples", "media"])
    ap.add_argument("names", nargs="*", help="pages (examples) or media names")
    ap.add_argument("--serve", default=str(DEFAULT_SERVE), help="the engine program (openiris2-serve)")
    ap.add_argument("--app", default=str(DEFAULT_APP), help="the app's program, for the media that show its screens")
    ap.add_argument("--check", action="store_true", help="generate: compare, write nothing; media: the rules")
    ap.add_argument("--stale", action="store_true", help="media: list what the code has moved on from")
    a = ap.parse_intermixed_args()
    if a.command == "generate":
        with Engine(a.serve) as engine:
            return 1 if generate(engine, a.check) else 0
    if a.command == "check":
        with Engine(a.serve) as engine:
            return 1 if check(engine) else 0
    if a.command == "examples":
        return 1 if examples(a.serve, a.names) else 0
    if a.stale:
        for name, n in media_stale():
            print(f"{name}: {n} commit(s) since it was made touch what it depends on")
        return 0
    if a.check:
        problems = media_check()
        for p in problems:
            print(p)
        print(f"media: {len(problems)} problem(s)")
        return 1 if problems else 0
    return media_make(a.serve, a.app, a.names)


if __name__ == "__main__":
    sys.exit(main())
