#!/usr/bin/env python3
"""Developer dashboard: code size and complexity, the class and include structure, the roadmap
and milestones, and what is in flight (branches, worktrees, the working tree).

    python3 scripts/dashboard.py            # writes build/dashboard/index.html
    python3 scripts/dashboard.py --open     # and opens it

Standard library only. Reads git, the sources and docs/roadmap.md and, through gh, the repo's issues and milestones. The
numbers are heuristics (a regex-level C++ reader, not a compiler): good for trends and for
spotting what is big, tangled or in a cycle; not exact. Run it again to refresh; history is cached
by commit in build/dashboard/history-cache.json.
"""
import argparse, collections, datetime, json, os, re, subprocess, sys, webbrowser

ROOT = subprocess.check_output(["git", "rev-parse", "--show-toplevel"], text=True,
                               cwd=os.path.dirname(os.path.abspath(__file__))).strip()
OUT = os.path.join(ROOT, "build", "dashboard")
CPP_EXT = (".cpp", ".hpp", ".h", ".c", ".cc", ".mm")
HEADER_EXT = (".hpp", ".h")


def git(*args, cwd=None):
    r = subprocess.run(["git", *args], cwd=cwd or ROOT, capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else ""


# ---------------------------------------------------------------- reading C++ roughly

_STRIP = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)


def _blank(m):
    s = m.group(0)
    if s[0] == "/":
        return re.sub(r"[^\n]", " ", s)          # a comment becomes spaces, lines kept
    return s[0] + "_" * (len(s) - 2) + s[-1]     # a string keeps its quotes, no braces inside


def strip(text):
    t = _STRIP.sub(_blank, text)
    # preprocessor lines (with continuations) are not code structure
    return re.sub(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", lambda m: re.sub(r"[^\n]", " ", m.group(0)), t, flags=re.M)


def count_lines(raw, stripped):
    code = comment = blank = 0
    for r, s in zip(raw.split("\n"), stripped.split("\n")):
        if not r.strip():
            blank += 1
        elif s.strip() or r.lstrip().startswith("#"):
            code += 1
        else:
            comment += 1
    return code, comment, blank


BRANCH = re.compile(r"\b(?:if|for|while|case|catch)\b|&&|\|\||\?(?!\?)")
CONTROL = {"if", "for", "while", "switch", "catch", "else", "do", "return"}
TYPE_KW = re.compile(r"\b(class|struct|union|enum)\b")
FUNC_NAME = re.compile(r"([~\w:<>]+)\s*\(")


def parse_scopes(stripped):
    """Functions and types from brace structure. Returns (functions, types).
    function: name, line, end, length, complexity.  type: name, kind, bases, line, end, start/end offsets."""
    funcs, types = [], []
    stack = []            # (kind, info)  kind: ns | type | func | block
    line_at = []          # offset -> line is computed lazily
    nl = [m.start() for m in re.finditer("\n", stripped)]

    def line_of(off):
        lo, hi = 0, len(nl)
        while lo < hi:
            mid = (lo + hi) // 2
            if nl[mid] < off:
                lo = mid + 1
            else:
                hi = mid
        return lo + 1

    last = 0
    for i, ch in enumerate(stripped):
        if ch == ";":
            last = i + 1
        elif ch == "{":
            head = stripped[last:i]
            htxt = head.strip()
            top = stack[-1][0] if stack else None
            if top in ("func", "block"):
                stack.append(("block", None))
            elif re.search(r"\bnamespace\b", htxt) or re.match(r'extern\s+"', htxt):
                stack.append(("ns", None))
            elif TYPE_KW.search(htxt) and not re.search(r"\)\s*(?:const|noexcept|override|final)?\s*$", htxt) \
                    and not htxt.endswith("=") and (top in (None, "ns", "type")):
                m = re.search(r"\b(class|struct|union)\s+(?:\[\[[^\]]*\]\]\s*)?(\w+)\s*(?:final\s*)?(?::\s*([^{]*))?$", htxt, re.S)
                if m and "=" not in htxt.split(m.group(1))[0][-3:]:
                    bases = []
                    if m.group(3):
                        for b in re.split(r",(?![^<]*>)", m.group(3)):
                            b = re.sub(r"\b(public|private|protected|virtual)\b", "", b).strip()
                            b = re.sub(r"<.*", "", b).split("::")[-1].strip()
                            if re.fullmatch(r"\w+", b or ""):
                                bases.append(b)
                    info = {"name": m.group(2), "kind": m.group(1), "bases": bases,
                            "line": line_of(i), "start": i}
                    types.append(info)
                    stack.append(("type", info))
                else:
                    stack.append(("block", None))
            elif htxt.endswith(")") or re.search(
                    r"\)\s*(?:const|noexcept|override|final|&|&&|\s|->[^;{=]*)*$", htxt) or re.search(r"\)\s*:\s*[^;]*$", htxt):
                if htxt.endswith("=") or not htxt:
                    stack.append(("block", None))
                else:
                    hm = None
                    for hm in FUNC_NAME.finditer(htxt):
                        if hm.group(1) not in CONTROL:
                            break
                    name = hm.group(1) if hm else "?"
                    info = {"name": name, "line": line_of(i), "start": i}
                    funcs.append(info)
                    stack.append(("func", info))
            else:
                stack.append(("block", None))
            last = i + 1
        elif ch == "}":
            if stack:
                kind, info = stack.pop()
                if info is not None:
                    info["end"] = line_of(i)
                    info["end_off"] = i
                    if kind == "func":
                        body = stripped[info["start"]:i]
                        info["length"] = info["end"] - info["line"] + 1
                        info["complexity"] = 1 + len(BRANCH.findall(body))
            last = i + 1
    funcs = [f for f in funcs if "end" in f]
    types = [t for t in types if "end" in t]
    return funcs, types


# ---------------------------------------------------------------- project layout

def area_of(path):
    p = path.split("/")
    if p[0] == "src" and len(p) > 1:
        return "core" if p[1] == "core" else p[1]
    if p[0] == "plugins" and len(p) > 1:
        return "plugin:" + p[1]
    if p[0] == "tests":
        return "tests"
    return p[0]


def is_test(path):
    return path.startswith("tests/") or "/tests/" in path or os.path.basename(path).startswith("test_")


def tracked_files():
    return [f for f in git("ls-files").split("\n") if f]


def module_of(path):
    stem = os.path.splitext(os.path.basename(path))[0]
    return f"{area_of(path)}/{stem}"


# ---------------------------------------------------------------- the code model

def analyze():
    files = [f for f in tracked_files() if f.endswith(CPP_EXT) and "/gen/" not in f]
    data = {}
    for f in files:
        try:
            raw = open(os.path.join(ROOT, f), encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        s = strip(raw)
        code, comment, blank = count_lines(raw, s)
        funcs, types = parse_scopes(s)
        data[f] = {"raw": raw, "s": s, "code": code, "comment": comment, "blank": blank,
                   "funcs": funcs, "types": types,
                   "includes": re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', raw, re.M)}

    # include resolution: by suffix among tracked files
    by_base = collections.defaultdict(list)
    for f in data:
        by_base[os.path.basename(f)].append(f)

    def resolve(frm, inc):
        cands = by_base.get(os.path.basename(inc), [])
        if not cands:
            return None
        exact = [c for c in cands if c.endswith("/" + inc) or c == inc]
        local = os.path.normpath(os.path.join(os.path.dirname(frm), inc))
        if local in data:
            return local
        if exact:
            return exact[0]
        return cands[0] if len(cands) == 1 else None

    file_edges = {f: sorted({r for r in (resolve(f, i) for i in d["includes"]) if r and r != f})
                  for f, d in data.items()}

    # modules: files sharing a directory-area and stem (foo.hpp + foo.cpp)
    mods = {}
    for f, d in data.items():
        m = mods.setdefault(module_of(f), {"id": module_of(f), "area": area_of(f), "files": [], "code": 0,
                                           "test": is_test(f), "funcs": 0, "max_cx": 0, "sum_cx": 0,
                                           "classes": 0, "max_len": 0})
        m["files"].append(f)
        m["code"] += d["code"]
        m["funcs"] += len(d["funcs"])
        m["classes"] += sum(1 for t in d["types"])
        for fn in d["funcs"]:
            m["max_cx"] = max(m["max_cx"], fn["complexity"])
            m["sum_cx"] += fn["complexity"]
            m["max_len"] = max(m["max_len"], fn["length"])
        m["test"] = m["test"] and is_test(f)
    f2m = {f: module_of(f) for f in data}

    medges = collections.Counter()
    for f, outs in file_edges.items():
        for o in outs:
            if f2m[f] != f2m[o]:
                medges[(f2m[f], f2m[o])] += 1
    # a module's .cpp including its own header is not coupling; a header's includes are
    out_m = collections.defaultdict(set)
    in_m = collections.defaultdict(set)
    for (a, b) in medges:
        out_m[a].add(b)
        in_m[b].add(a)

    # blast radius: how many files recompile when this file's content changes (header closure)
    rev = collections.defaultdict(set)
    for f, outs in file_edges.items():
        for o in outs:
            rev[o].add(f)

    def reach(f):
        seen, todo = set(), [f]
        while todo:
            x = todo.pop()
            for y in rev.get(x, ()):
                if y not in seen:
                    seen.add(y)
                    todo.append(y)
        return seen
    blast = {f: len(reach(f)) for f in data if f.endswith(HEADER_EXT)}
    for m in mods.values():
        hs = [blast[f] for f in m["files"] if f in blast]
        m["blast"] = max(hs) if hs else 0
        m["fan_out"] = len(out_m[m["id"]])
        m["fan_in"] = len(in_m[m["id"]])
        tot = m["fan_in"] + m["fan_out"]
        m["instability"] = round(m["fan_out"] / tot, 2) if tot else 0
        m["headers"] = [f for f in m["files"] if f.endswith(HEADER_EXT)]

    # cycles among modules (Tarjan)
    sys.setrecursionlimit(10000)
    index, low, onst, st, sccs, counter = {}, {}, set(), [], [], [0]

    def strong(v):
        index[v] = low[v] = counter[0]; counter[0] += 1
        st.append(v); onst.add(v)
        for w in out_m.get(v, ()):
            if w not in index:
                strong(w); low[v] = min(low[v], low[w])
            elif w in onst:
                low[v] = min(low[v], index[w])
        if low[v] == index[v]:
            comp = []
            while True:
                w = st.pop(); onst.discard(w); comp.append(w)
                if w == v:
                    break
            if len(comp) > 1:
                sccs.append(sorted(comp))
    for v in list(mods):
        if v not in index:
            strong(v)
    cyc_of = {m: i for i, c in enumerate(sccs) for m in c}
    for m in mods.values():
        m["cycle"] = cyc_of.get(m["id"], -1)

    # classes: definitions, bases, and which other classes a class's own body names
    classes = []
    for f, d in data.items():
        for t in d["types"]:
            body = d["s"][t["start"]:t["end_off"]]
            depth1 = _depth1(body)
            classes.append({"id": f"{module_of(f)}::{t['name']}", "name": t["name"], "kind": t["kind"],
                            "module": module_of(f), "area": area_of(f), "file": f, "line": t["line"],
                            "loc": t["end"] - t["line"] + 1, "bases": t["bases"], "test": is_test(f),
                            "methods": depth1[0], "fields": depth1[1], "body": body})
    names = collections.defaultdict(list)
    for c in classes:
        names[c["name"]].append(c)
    for c in classes:
        toks = set(re.findall(r"\b[A-Za-z_]\w*\b", c.pop("body")))
        uses = []
        for tk in toks:
            if tk == c["name"] or tk not in names:
                continue
            tgt = names[tk]
            if len(tgt) > 1:
                same = [x for x in tgt if x["module"] == c["module"]]
                tgt = same[:1] if same else []
            if tgt:
                uses.append(tgt[0]["id"])
        c["uses"] = sorted(set(uses))
        c["bases_ids"] = [names[b][0]["id"] for b in c["bases"] if len(names.get(b, [])) == 1]
    cin = collections.Counter(u for c in classes for u in c["uses"])
    for c in classes:
        c["used_by"] = cin[c["id"]]

    functions = []
    for f, d in data.items():
        for fn in d["funcs"]:
            functions.append({"name": fn["name"], "file": f, "line": fn["line"], "length": fn["length"],
                              "cx": fn["complexity"], "area": area_of(f), "test": is_test(f)})
    files_out = [{"path": f, "area": area_of(f), "test": is_test(f), "code": d["code"], "comment": d["comment"],
                  "funcs": len(d["funcs"]), "classes": len(d["types"]),
                  "max_cx": max((x["complexity"] for x in d["funcs"]), default=0),
                  "sum_cx": sum(x["complexity"] for x in d["funcs"]),
                  "includes": len(file_edges[f]),
                  "blast": blast.get(f, 0)} for f, d in data.items()]
    return {
        "files": files_out,
        "modules": list(mods.values()),
        "module_edges": [{"s": a, "t": b, "w": w} for (a, b), w in medges.items()],
        "cycles": sccs,
        "classes": classes,
        "functions": sorted(functions, key=lambda x: -x["cx"])[:400],
        "all_function_cx": [fn["cx"] for fn in functions if not fn["test"]],
        "all_function_len": [fn["length"] for fn in functions if not fn["test"]],
    }


def _depth1(body):
    """Roughly: statements directly inside a class body: methods (have a '(') and fields."""
    depth, cur, methods, fields = 0, [], 0, 0
    for ch in body[1:]:
        if ch == "{":
            depth += 1
            if depth == 1:
                cur.append(" ")
        elif ch == "}":
            depth -= 1
            if depth == 0:
                t = "".join(cur)
                if "(" in t and not re.search(r"\b(class|struct|enum|union)\b", t):
                    methods += 1
                    cur = []
        elif depth == 0:
            if ch == ";":
                t = "".join(cur).strip()
                if t and not t.endswith(":") and not re.match(r"(using|typedef|friend|static_assert)\b", t):
                    if "(" in t:
                        methods += 1
                    else:
                        fields += 1
                cur = []
            else:
                cur.append(ch)
    return methods, fields


# ---------------------------------------------------------------- history

_BR = re.compile(r"\b(?:if|for|while|case|catch)\b|&&|\|\||\?(?!\?)")


def history(samples=36):
    os.makedirs(OUT, exist_ok=True)
    cache_path = os.path.join(OUT, "history-cache.json")
    try:
        cache = json.load(open(cache_path))
    except Exception:
        cache = {}
    revs = [l.split() for l in git("log", "--first-parent", "main", "--format=%H %ct").split("\n") if l]
    revs.reverse()
    if len(revs) > samples:
        step = (len(revs) - 1) / (samples - 1)
        revs = [revs[round(i * step)] for i in range(samples)]
    out = []
    for sha, ts in revs:
        if sha not in cache:
            cache[sha] = snapshot(sha)
        if not cache[sha]["files"]:
            continue
        out.append({"sha": sha[:7], "date": datetime.datetime.fromtimestamp(int(ts)).strftime("%Y-%m-%d"), **cache[sha]})
    json.dump(cache, open(cache_path, "w"))
    return out


def snapshot(sha):
    names = [l for l in git("ls-tree", "-r", "--name-only", sha).split("\n")
             if l.endswith(CPP_EXT) and "/gen/" not in l]
    p = subprocess.Popen(["git", "cat-file", "--batch"], cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    by = collections.Counter()
    classes = functions = 0
    for n in names:
        p.stdin.write(f"{sha}:{n}\n".encode()); p.stdin.flush()
        hdr = p.stdout.readline().split()
        if len(hdr) < 3:
            continue
        data = p.stdout.read(int(hdr[2]) + 1)[:-1].decode("utf-8", "replace")
        s = strip(data)
        code = sum(1 for l in s.split("\n") if l.strip())
        key = "tests" if is_test(n) else ("core" if area_of(n) == "core" else
                                          "plugins" if area_of(n).startswith("plugin:") else "app & tools")
        by[key] += code
        classes += len(re.findall(r"\b(?:class|struct)\s+\w+\s*(?:final\s*)?(?::[^;{]*)?\{", s))
    p.stdin.close(); p.wait()
    return {"loc": dict(by), "classes": classes, "files": len(names)}


# ---------------------------------------------------------------- roadmap, milestones, git state

def parse_roadmap():
    path = os.path.join(ROOT, "docs", "roadmap.md")
    if not os.path.exists(path):
        return {}
    text = open(path).read()
    clean = lambda s: re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", re.sub(r"\*\*|`", "", s)).strip()
    nxt = []
    for m in re.finditer(r"^\|\s*(\d+)\s*\|\s*(.+?)\s*\|[^\n]*\|\s*([^|\n]+?)\s*\|$", text, re.M):
        nxt.append({"n": int(m.group(1)), "title": clean(m.group(2)), "size": clean(m.group(3))})
    done = []
    sec = re.search(r"^## Done\n(.*?)(?=^## |\Z)", text, re.M | re.S)
    if sec:
        for m in re.finditer(r"^\|\s*(\d{4}-\d\d-\d\d)\s*\|\s*(.+?)\s*\|$", sec.group(1), re.M):
            t = clean(m.group(2))
            done.append({"date": m.group(1), "title": re.split(r"(?<=[.:;]) ", t)[0][:150]})
    dec = []
    sec = re.search(r"^## Decisions waiting on the PI\n(.*?)(?=^## |\Z)", text, re.M | re.S)
    if sec:
        dec = [clean(re.split(r"[:,]", m.group(1))[0]) for m in re.finditer(r"^- (.+)$", sec.group(1), re.M)]
    backlog = collections.OrderedDict()
    sec = re.search(r"^## Backlog\n(.*?)(?=^## |\Z)", text, re.M | re.S)
    if sec:
        for g in re.split(r"^### ", sec.group(1), flags=re.M)[1:]:
            title, _, body = g.partition("\n")
            backlog[title.strip()] = [clean(re.split(r"[.:]", m.group(1))[0])[:110]
                                      for m in re.finditer(r"^- (.+?)(?=\n- |\n\n|\Z)", body, re.M | re.S)]
    return {"next": nxt, "done": done, "decisions": dec, "backlog": backlog}


def git_state():
    wts = []
    cur = {}
    for line in git("worktree", "list", "--porcelain").split("\n") + [""]:
        if not line:
            if cur:
                wts.append(cur); cur = {}
        else:
            k, _, v = line.partition(" ")
            cur[k] = v
    work = []
    for w in wts:
        p = w.get("worktree")
        if not p or not os.path.isdir(p):
            continue
        br = w.get("branch", "").replace("refs/heads/", "") or "(detached " + w.get("HEAD", "")[:7] + ")"
        st = [l for l in git("status", "--porcelain", cwd=p).split("\n") if l]
        ab = git("rev-list", "--left-right", "--count", "main...HEAD", cwd=p).split()
        last = git("log", "-1", "--format=%cs|%s", cwd=p).strip().split("|", 1)
        work.append({"path": p.replace(os.path.expanduser("~"), "~"), "branch": br, "dirty": len(st),
                     "behind": int(ab[0]) if ab else 0, "ahead": int(ab[1]) if ab else 0,
                     "last": last[0], "subject": last[1] if len(last) > 1 else "", "main": p == ROOT})
    branches = []
    merged = set(l.strip("* +") for l in git("branch", "--merged", "main").split("\n") if l.strip())
    for l in git("for-each-ref", "--sort=-committerdate", "--format=%(refname:short)|%(committerdate:short)|%(subject)",
                 "refs/heads").split("\n"):
        if not l:
            continue
        n, d, s = l.split("|", 2)
        ab = git("rev-list", "--left-right", "--count", f"main...{n}").split()
        branches.append({"name": n, "date": d, "subject": s[:110], "merged": n in merged,
                         "ahead": int(ab[1]) if ab else 0, "behind": int(ab[0]) if ab else 0})
    # the working tree of this checkout, grouped by area, with lines changed
    tree = collections.defaultdict(lambda: {"files": 0, "add": 0, "del": 0, "paths": []})
    num = {}
    for l in git("diff", "HEAD", "--numstat").split("\n"):
        p = l.split("\t")
        if len(p) == 3:
            num[p[2]] = (int(p[0]) if p[0].isdigit() else 0, int(p[1]) if p[1].isdigit() else 0)
    for l in git("status", "--porcelain").split("\n"):
        if not l:
            continue
        f = l[3:].strip()
        a = area_of(f) if not f.startswith("docs/") else "docs"
        t = tree[a]
        t["files"] += 1
        t["add"] += num.get(f, (0, 0))[0]
        t["del"] += num.get(f, (0, 0))[1]
        t["paths"].append(f)
    commits = collections.Counter()
    for d in git("log", "main", "--since=16 weeks ago", "--format=%cs").split("\n"):
        if d:
            y, w, _ = datetime.date.fromisoformat(d).isocalendar()
            commits[f"{y}-W{w:02d}"] += 1
    return {"worktrees": work, "branches": branches, "tree": tree and dict(tree), "commits_per_week": dict(sorted(commits.items()))}


def github_plan():
    """The plan lives in GitHub issues and milestones (labels: enhancement, bug, decision, active)."""
    raw = git_gh("issue", "list", "--state", "all", "--limit", "500", "--json",
                 "number,title,state,labels,milestone,url")
    ms = git_gh("api", "repos/:owner/:repo/milestones?state=all&per_page=100")
    if raw is None:
        return {"error": "gh not available or not logged in", "milestones": [], "wip_limit": 3}
    def status(i):
        names = [l["name"] for l in i["labels"]]
        return ("done" if i["state"] == "CLOSED" else "active" if "active" in names
                else "decision" if "decision" in names else "bug" if "bug" in names else "todo")
    by = collections.OrderedDict((m["title"], {"id": m["number"], "title": m["title"], "goal": m.get("description") or "",
                                               "features": []}) for m in (ms or []))
    by["Unplanned"] = {"id": 0, "title": "Unplanned (no milestone)", "goal": "Backlog, bugs and decisions not yet given a milestone: drag them in on GitHub.", "features": []}
    for i in sorted(raw, key=lambda i: i["number"]):
        key = i["milestone"]["title"] if i.get("milestone") else "Unplanned"
        by.setdefault(key, {"id": -1, "title": key, "goal": "", "features": []})["features"].append(
            {"n": i["number"], "title": i["title"], "status": status(i), "url": i["url"],
             "note": ", ".join(l["name"] for l in i["labels"] if l["name"].startswith("area:"))})
    return {"wip_limit": 3, "milestones": list(by.values())}


def git_gh(*args):
    try:
        r = subprocess.run(["gh", *args], cwd=ROOT, capture_output=True, text=True, timeout=60)
        return json.loads(r.stdout) if r.returncode == 0 else None
    except Exception:
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--open", action="store_true")
    ap.add_argument("--samples", type=int, default=36, help="commits sampled for the history charts")
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    print("reading the sources...", file=sys.stderr)
    code = analyze()
    print("sampling history...", file=sys.stderr)
    payload = {"generated": datetime.datetime.now().strftime("%Y-%m-%d %H:%M"),
               "commit": git("rev-parse", "--short", "HEAD").strip(),
               "code": code, "history": history(a.samples), "roadmap": parse_roadmap(),
               "state": git_state(), "plan": github_plan()}
    tpl = open(os.path.join(ROOT, "scripts", "dashboard.html")).read()
    html = tpl.replace("/*DATA*/null", json.dumps(payload, separators=(",", ":")))
    path = os.path.join(OUT, "index.html")
    open(path, "w").write(html)
    print(path)
    if a.open:
        webbrowser.open("file://" + path)


if __name__ == "__main__":
    main()
