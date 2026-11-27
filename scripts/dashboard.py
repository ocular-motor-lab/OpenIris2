#!/usr/bin/env python3
"""Code metrics dashboard: the structure of the code at a glance and how its size, complexity and
interdependencies evolve over time.

    python3 scripts/dashboard.py            # writes build/dashboard/index.html
    python3 scripts/dashboard.py --open     # and opens it

Standard library only. Reads the working tree and samples main's history (cached per commit in
build/dashboard/history-cache.json). The numbers come from a regex-level C++ reader, not a compiler:
good for trends and outliers, not exact. Folders are today's src/core folders; older commits are
projected onto them by module name. A header-only module goes to the folder that includes it most.
The plan (milestones, issues) lives on GitHub, not here.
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





# ---------------------------------------------------------------- project layout

VERSION = 5          # bump when a metric changes: the cached history is dropped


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


def module_of(path):
    return f"{area_of(path)}/{os.path.splitext(os.path.basename(path))[0]}"


def core_dir(path):
    """The folder under src/core a source file sits in (None for the flat include/ and the old src/)."""
    p = path.split("/")
    return p[2] if len(p) > 3 and p[:2] == ["src", "core"] and p[2] not in ("include", "gen", "src") else None


def read_now():
    names = git("ls-files", "--cached", "--others", "--exclude-standard").split("\n")
    out = {}
    for f in sorted(set(n for n in names if n.endswith(CPP_EXT) and "/gen/" not in n)):
        try:
            out[f] = open(os.path.join(ROOT, f), encoding="utf-8", errors="replace").read()
        except OSError:
            pass
    return out


def read_commit(sha):
    names = [l for l in git("ls-tree", "-r", "--name-only", sha).split("\n")
             if l.endswith(CPP_EXT) and "/gen/" not in l]
    p = subprocess.Popen(["git", "cat-file", "--batch"], cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    out = {}
    for n in names:
        p.stdin.write(f"{sha}:{n}\n".encode()); p.stdin.flush()
        hdr = p.stdout.readline().split()
        if len(hdr) < 3:
            continue
        out[n] = p.stdout.read(int(hdr[2]) + 1)[:-1].decode("utf-8", "replace")
    p.stdin.close(); p.wait()
    return out


# ---------------------------------------------------------------- one snapshot of the code

def scc(nodes, out):
    """Strongly connected components with more than one node (Tarjan)."""
    index, low, onst, st, comps, c = {}, {}, set(), [], [], [0]

    def go(v):
        index[v] = low[v] = c[0]; c[0] += 1
        st.append(v); onst.add(v)
        for w in out.get(v, ()):
            if w not in index:
                go(w); low[v] = min(low[v], low[w])
            elif w in onst:
                low[v] = min(low[v], index[w])
        if low[v] == index[v]:
            comp = []
            while True:
                w = st.pop(); onst.discard(w); comp.append(w)
                if w == v:
                    break
            if len(comp) > 1:
                comps.append(sorted(comp))
    for v in nodes:
        if v not in index:
            go(v)
    return comps


def analyze(texts, detail=True):
    """Everything measured on a set of files {path: text}. Folders are assigned later (assign_folders)."""
    data = {}
    for f, raw in texts.items():
        s = strip(raw)
        code, comment, _ = count_lines(raw, s)
        funcs, types = parse_scopes(s)
        data[f] = {"s": s, "code": code, "comment": comment, "funcs": funcs, "types": types,
                   "includes": re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', raw, re.M)}
    by_base = collections.defaultdict(list)
    for f in data:
        by_base[os.path.basename(f)].append(f)

    def resolve(frm, inc):
        local = os.path.normpath(os.path.join(os.path.dirname(frm), inc))
        if local in data:
            return local
        cands = by_base.get(os.path.basename(inc), [])
        exact = [c for c in cands if c.endswith("/" + inc) or c == inc]
        return exact[0] if exact else (cands[0] if len(cands) == 1 else None)

    file_edges = {f: sorted({r for r in (resolve(f, i) for i in d["includes"]) if r and r != f})
                  for f, d in data.items()}
    f2m = {f: module_of(f) for f in data}
    test_f = {f: is_test(f) for f in data}
    mods = {}
    for f, d in data.items():
        m = mods.setdefault(f2m[f], {"id": f2m[f], "area": area_of(f), "files": [], "code": 0, "test": True,
                                     "funcs": 0, "max_cx": 0, "max_len": 0, "classes": 0})
        m["files"].append(f)
        m["code"] += d["code"]
        m["funcs"] += len(d["funcs"])
        m["classes"] += len(d["types"])
        m["test"] = m["test"] and test_f[f]
        for fn in d["funcs"]:
            m["max_cx"] = max(m["max_cx"], fn["complexity"])
            m["max_len"] = max(m["max_len"], fn["length"])
    prod_m = {k for k, m in mods.items() if not m["test"]}
    medges = collections.Counter()
    for f, outs in file_edges.items():
        for o in outs:
            if f2m[f] != f2m[o] and f2m[f] in prod_m and f2m[o] in prod_m:
                medges[(f2m[f], f2m[o])] += 1
    out_m, in_m = collections.defaultdict(set), collections.defaultdict(set)
    for a, b in medges:
        out_m[a].add(b); in_m[b].add(a)
    # rebuild blast: non-test files that recompile when a file changes (reverse include closure)
    rev = collections.defaultdict(set)
    for f, outs in file_edges.items():
        for o in outs:
            rev[o].add(f)
    n_prod_files = sum(1 for f in data if not test_f[f])

    def blast(f):
        seen, todo = set(), [f]
        while todo:
            for y in rev.get(todo.pop(), ()):
                if y not in seen:
                    seen.add(y); todo.append(y)
        return sum(1 for y in seen if not test_f[y])
    blasts = {f: blast(f) for f in data if f.endswith(HEADER_EXT) and not test_f[f]}
    for m in mods.values():
        m["blast"] = max((blasts[f] for f in m["files"] if f in blasts), default=0)
        m["fan_out"], m["fan_in"] = len(out_m[m["id"]]), len(in_m[m["id"]])
    cycles = scc(sorted(prod_m), out_m)
    cyc_of = {x: i for i, c in enumerate(cycles) for x in c}
    for m in mods.values():
        m["cycle"] = cyc_of.get(m["id"], -1)

    fns = [(f, fn) for f, d in data.items() if not test_f[f] for fn in d["funcs"]]
    cx = sorted(fn["complexity"] for _, fn in fns)
    ln = [fn["length"] for _, fn in fns]
    classes_n = sum(len(d["types"]) for f, d in data.items() if not test_f[f])
    pm = [m for m in mods.values() if not m["test"]]
    summary = {
        "files": n_prod_files, "test_files": len(data) - n_prod_files,
        "loc_by_module": {m["id"]: m["code"] for m in pm},
        "tests": sum(m["code"] for m in mods.values() if m["test"]),
        "comments": round(sum(d["comment"] for f, d in data.items() if not test_f[f]) /
                          max(1, sum(d["code"] for f, d in data.items() if not test_f[f])), 3),
        "functions": len(cx), "classes": classes_n, "modules": len(pm),
        "edges": len(medges), "medges": [[a, b] for a, b in medges],
        "fan_out_mean": round(sum(m["fan_out"] for m in pm) / max(1, len(pm)), 2),
        "fan_in_max": max((m["fan_in"] for m in pm), default=0),
        "cycles": len(cycles), "cycle_modules": sum(len(c) for c in cycles),
        "largest_cycle": max((len(c) for c in cycles), default=0),
        "blast_max": max(blasts.values(), default=0),
        "blast_mean_pct": round(100 * sum(blasts.values()) / max(1, len(blasts)) / max(1, n_prod_files), 1),
        "cx_mean": round(sum(cx) / max(1, len(cx)), 2), "cx_p90": cx[int(.9 * len(cx))] if cx else 0,
        "cx_max": cx[-1] if cx else 0, "cx_ge20": sum(1 for c in cx if c >= 20), "cx_ge50": sum(1 for c in cx if c >= 50),
        "len_ge100": sum(1 for l in ln if l >= 100), "len_ge200": sum(1 for l in ln if l >= 200),
        "len_max": max(ln, default=0),
    }
    if not detail:
        return summary, None
    # classes: definitions, bases, and which other classes a class's own body names
    classes = []
    for f, d in data.items():
        for t in d["types"]:
            body = d["s"][t["start"]:t["end_off"]]
            mt, fl = _depth1(body)
            classes.append({"id": f"{f2m[f]}::{t['name']}", "name": t["name"], "kind": t["kind"], "module": f2m[f],
                            "area": area_of(f), "file": f, "line": t["line"], "loc": t["end"] - t["line"] + 1,
                            "bases": t["bases"], "test": test_f[f], "methods": mt, "fields": fl, "body": body})
    names = collections.defaultdict(list)
    for c in classes:
        names[c["name"]].append(c)
    for c in classes:
        toks = set(re.findall(r"\b[A-Za-z_]\w*\b", c.pop("body")))
        uses = set()
        for tk in toks:
            if tk != c["name"] and tk in names:
                tgt = names[tk]
                if len(tgt) > 1:
                    tgt = [x for x in tgt if x["module"] == c["module"]][:1]
                if tgt:
                    uses.add(tgt[0]["id"])
        c["uses"] = sorted(uses)
        c["bases_ids"] = [names[b][0]["id"] for b in c["bases"] if len(names.get(b, [])) == 1]
    byid = {c["id"]: c for c in classes}

    def depth(c, seen=()):
        return 1 + max((depth(byid[b], seen + (c["id"],)) for b in c["bases_ids"] if b in byid and b not in seen), default=0)
    cin = collections.Counter(u for c in classes for u in c["uses"])
    for c in classes:
        c["used_by"] = cin[c["id"]]
        c["depth"] = depth(c)
    functions = sorted(({"name": fn["name"], "file": f, "line": fn["line"], "length": fn["length"], "cx": fn["complexity"],
                         "area": area_of(f)} for f, fn in fns), key=lambda x: -x["cx"])
    files = [{"path": f, "area": area_of(f), "test": test_f[f], "code": d["code"], "funcs": len(d["funcs"]),
              "max_cx": max((x["complexity"] for x in d["funcs"]), default=0), "blast": blasts.get(f, 0)}
             for f, d in data.items()]
    return summary, {"files": files, "modules": list(mods.values()),
                     "module_edges": [{"s": a, "t": b, "w": w} for (a, b), w in medges.items()],
                     "cycles": cycles, "classes": classes, "functions": functions[:300],
                     "cx_all": cx, "len_all": ln}


# ---------------------------------------------------------------- folders and layers

def assign_folders(detail):
    """A module's folder: the src/core folder of its .cpp; a header-only module goes where it is
    included from most (a stated heuristic: the headers are still flat). Other areas are their own folder."""
    mods = {m["id"]: m for m in detail["modules"] if not m["test"]}
    folder = {}
    for mid, m in mods.items():
        if m["area"] != "core":
            folder[mid] = m["area"]
            continue
        d = [core_dir(f) for f in m["files"] if core_dir(f)]
        if d:
            folder[mid] = d[0]
    for _ in range(3):
        votes = collections.defaultdict(collections.Counter)
        for e in detail["module_edges"]:
            if e["t"] in mods and e["t"] not in folder and e["s"] in folder and mods[e["t"]]["area"] == "core":
                votes[e["t"]][folder[e["s"]]] += e["w"]
        for mid, v in votes.items():
            folder[mid] = v.most_common(1)[0][0]
    for mid, m in mods.items():
        folder.setdefault(mid, "core: other")
    return folder


def els_order(nodes, w):
    """A top-to-bottom order with few edges pointing upward (Eades-Lin-Smyth greedy)."""
    rest, top, bottom = set(nodes), [], []
    out, inn = collections.Counter(), collections.Counter()
    for (a, b), n in w.items():
        out[a] += n; inn[b] += n

    def active(v, side):
        return sum(n for (a, b), n in w.items() if (a if side == "out" else b) == v and a in rest and b in rest)
    while rest:
        moved = True
        while moved:
            moved = False
            for v in sorted(rest):
                if active(v, "out") == 0:
                    bottom.insert(0, v); rest.discard(v); moved = True
                elif active(v, "in") == 0:
                    top.append(v); rest.discard(v); moved = True
        if rest:
            v = max(sorted(rest), key=lambda x: active(x, "out") - active(x, "in"))
            top.append(v); rest.discard(v)
    order = top + bottom

    def cost(o):
        p = {f: i for i, f in enumerate(o)}
        return sum(n for (a, b), n in w.items() if p[a] > p[b])
    best, improved = cost(order), True
    while improved:                      # move one node at a time to where it points upward least
        improved = False
        for v in list(order):
            rest = [x for x in order if x != v]
            for i in range(len(rest) + 1):
                cand = rest[:i] + [v] + rest[i:]
                c = cost(cand)
                if c < best:
                    order, best, improved = cand, c, True
    return order


def folder_edges_of(medges, folder):
    c = collections.Counter()
    for a, b in medges:
        fa, fb = folder.get(a), folder.get(b)
        if fa and fb and fa != fb:
            c[(fa, fb)] += 1
    return c


def architecture(detail, folder):
    mods = {m["id"]: m for m in detail["modules"] if not m["test"]}
    fe = folder_edges_of([(e["s"], e["t"]) for e in detail["module_edges"]], folder)
    order = els_order(sorted(set(folder.values())), fe)
    pos = {f: i for i, f in enumerate(order)}
    back = {k for k in fe if pos[k[0]] > pos[k[1]]}
    # row = distance to the bottom along the forward edges
    height = {}

    def h(f):
        if f not in height:
            height[f] = 0
            height[f] = max((h(b) + 1 for (a, b) in fe if a == f and (a, b) not in back), default=0)
        return height[f]
    top = max(h(f) for f in order)
    nodes = []
    for f in order:
        ms = [m for mid, m in mods.items() if folder[mid] == f]
        fns = [x for x in detail["functions"] if folder.get(module_of(x["file"])) == f]
        nodes.append({"id": f, "row": top - h(f), "pos": pos[f], "loc": sum(m["code"] for m in ms),
                      "modules": len(ms), "max_cx": max((m["max_cx"] for m in ms), default=0),
                      "funcs": sum(m["funcs"] for m in ms), "classes": sum(m["classes"] for m in ms),
                      "cycle_modules": sum(1 for m in ms if m["cycle"] >= 0)})
    return {"nodes": nodes, "edges": [{"s": a, "t": b, "n": n, "back": (a, b) in back} for (a, b), n in fe.items()],
            "order": order, "folders": sorted(set(folder.values())),
            "cycles": scc(order, {a: [b for (x, b) in fe if x == a] for a in order})}


def finalize(s, folder, order):
    """The folder-level numbers of a snapshot, with today's folders and layering."""
    pos = {f: i for i, f in enumerate(order)}
    loc = collections.Counter()
    for mid, c in s["loc_by_module"].items():
        loc[folder.get(mid, "core: other" if mid.startswith("core/") else mid.split("/")[0])] += c
    fe = folder_edges_of([tuple(e) for e in s["medges"]], folder)
    back = [(k, n) for k, n in fe.items() if k[0] in pos and k[1] in pos and pos[k[0]] > pos[k[1]]]
    out = {k: v for k, v in s.items() if k not in ("loc_by_module", "medges")}
    out.update(loc=dict(loc), loc_total=sum(loc.values()), back_edges=sum(n for _, n in back), back_pairs=len(back),
               density=round(s["edges"] / max(1, s["modules"]), 2))
    return out


# ---------------------------------------------------------------- history

def sample_commits(n):
    rows = [l.split(" ", 2) for l in git("log", "--first-parent", "main", "--format=%H %ct %s").split("\n") if l]
    rows.reverse()
    if len(rows) > n:
        step = (len(rows) - 1) / (n - 1)
        rows = [rows[round(i * step)] for i in range(n)]
    return rows


def history(n, folder_now, order):
    os.makedirs(OUT, exist_ok=True)
    cache_path = os.path.join(OUT, "history-cache.json")
    try:
        cache = json.load(open(cache_path))
    except Exception:
        cache = {}
    if cache.get("_version") != VERSION:
        cache = {"_version": VERSION}
    out = []
    rows = sample_commits(n)
    for i, (sha, ts, subject) in enumerate(rows):
        if sha not in cache:
            print(f"  history {i + 1}/{len(rows)} {sha[:7]}", file=sys.stderr)
            cache[sha] = analyze(read_commit(sha), detail=False)[0]
            json.dump(cache, open(cache_path, "w"))
        s = cache[sha]
        if not s["files"]:
            continue
        out.append({"sha": sha[:7], "t": int(ts), "subject": subject[:90], **finalize(s, folder_now, order)})
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--open", action="store_true")
    ap.add_argument("--samples", type=int, default=45, help="commits sampled for the evolution charts")
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    print("reading the sources...", file=sys.stderr)
    summary, detail = analyze(read_now())
    folder = assign_folders(detail)
    arch = architecture(detail, folder)
    for m in detail["modules"]:
        m["folder"] = "tests" if m["test"] else folder.get(m["id"])
    for c in detail["classes"]:
        c["folder"] = folder.get(c["module"], "tests" if c["test"] else None)
    hist = history(a.samples, folder, arch["order"])
    now = {"sha": "now", "t": int(datetime.datetime.now().timestamp()), "subject": "working tree",
           **finalize(summary, folder, arch["order"])}
    payload = {"generated": datetime.datetime.now().strftime("%Y-%m-%d %H:%M"),
               "commit": git("rev-parse", "--short", "HEAD").strip(), "code": detail, "arch": arch,
               "history": hist + [now]}
    tpl = open(os.path.join(ROOT, "scripts", "dashboard.html")).read()
    path = os.path.join(OUT, "index.html")
    open(path, "w").write(tpl.replace("/*DATA*/null", json.dumps(payload, separators=(",", ":"))))
    print(path)
    if a.open:
        webbrowser.open("file://" + path)


if __name__ == "__main__":
    main()
