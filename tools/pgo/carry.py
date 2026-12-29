#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Carries a compiler profile (clang -fprofile-instr-generate) over to changed sources, so that nobody has to record it on the console again.

    carry.py --old OLD/compile_commands.json --new NEW/compile_commands.json --profile old.profdata --out new.profdata a.cpp b.cpp ...
             [--clang clang++] [--profdata llvm-profdata] [--work DIR] [--report]

A function whose flow changed has another hash; clang then drops its record and builds it as if it never ran. Ten such functions on the hot path
can cost more than your change gained. This tool compiles the named files of both trees far enough to get clang's coverage regions and
hashes, matches the regions through the unchanged lines around them, solves for the new counters, and writes records under the new hashes.

Taken over as they are: records that still fit, and lambdas whose number alone changed. Solved: counters whose region is on an unchanged line, and what
follows from them. Guessed: the rest (new branches half as often as what surrounds them). --report lists the hottest functions with how many
counters were guessed, and new functions that have no record at all: give those a look. Record again when guesses pile up.
"""
import argparse, collections, difflib, json, os, re, shlex, shutil, subprocess, sys, tempfile

REGION = re.compile(r"^  (?:(\w+),)?File (\d+), (\d+):(\d+) -> (\d+):(\d+) = (.*?)(?: \(Expanded file = \d+\))?$")
MASK = (1 << 64) - 1


def run(cmd, cwd=None):
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=cwd, errors="replace")
    if r.returncode:
        sys.exit("failed: %s\n%s" % (" ".join(cmd)[:300], r.stderr[-2000:]))
    return r.stdout


def command(db, file):
    for e in json.load(open(db, encoding="utf-8")):
        folder = e.get("directory", os.path.dirname(os.path.abspath(db)))
        path = os.path.normpath(os.path.join(folder, e["file"]))
        if path.replace(os.sep, "/").endswith("/" + file.replace(os.sep, "/").lstrip("/")):
            return folder, path, list(e.get("arguments") or shlex.split(e["command"]))
    sys.exit("%s: not in %s" % (file, db))


def look(db, file, clang, work, tag):
    """{profile name: (hash, counters, source file, regions)} of one source"""
    folder, path, args = command(db, file)
    keep, skip = [], False
    for x in args[1:]:
        if skip:
            skip = False
        elif x in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
        elif x in ("-c", "-MD", "-MMD", "-MP") or x.startswith(("-O", "-flto", "-fprofile", "-fcs-profile", "-g")):
            pass
        else:
            keep.append(x)
    ll = os.path.join(work, tag + "_" + os.path.basename(file) + ".ll")
    cov = run([clang or args[0]] + keep + ["-O0", "-gline-tables-only", "-fprofile-instr-generate", "-fcoverage-mapping", "-Xclang", "-dump-coverage-mapping",
               "-Xclang", "-disable-llvm-passes", "-S", "-emit-llvm", "-o", ll], folder)
    regions, cur = collections.defaultdict(list), None
    for l in cov.split("\n"):
        if l and l[0] != " " and l.endswith(":"):
            cur = l[:-1] if l[:-1] not in regions else None
        elif cur is not None:
            m = REGION.match(l)
            if m and m[2] == "0":
                regions[cur].append((m[1] or "Code", (int(m[3]), int(m[4])), (int(m[5]), int(m[6])), m[7]))
    names, counts, of, meta, fn = {}, {}, {}, {}, None
    for l in open(ll, encoding="utf-8", errors="replace"):
        if l[0] == "@" and "__profn_" in l[:12]:
            m = re.match(r'@"?(__profn_[^"\s]+)"? = .*? c"([^"]*)"', l)
            if m:
                names[m[1]] = re.sub(r"\\([0-9A-Fa-f]{2})", lambda q: chr(int(q[1], 16)), m[2])
        elif l.startswith("define "):
            m = re.search(r"!dbg (!\d+)", l)
            fn = m[1] if m else None
        elif "@llvm.instrprof.increment(" in l:
            m = re.search(r'ptr @"?(__profn_[^",]+)"?, i64 (-?\d+), i32 (\d+)', l)
            if m and m[1] not in counts:
                counts[m[1]], of[m[1]] = (int(m[2]) & MASK, int(m[3])), fn
        elif l[0] == "!" and ("DISubprogram" in l or "DIFile" in l):
            k, v = l.split(" = ", 1)
            meta[k] = v
    out = {}
    for sym, (h, n) in counts.items():
        name = names.get(sym, sym[8:])
        sub = re.search(r"file: (!\d+)", meta.get(of[sym] or "", ""))
        fil = re.search(r'filename: "([^"]*)"(?:, directory: "([^"]*)")?', meta.get(sub[1], "")) if sub else None
        src = os.path.normpath(os.path.join(fil[2] or folder, fil[1])) if fil else path
        out[name] = (h, n, src, regions.get(name, []))
    return out


def records(text):
    """[(name, hash, [counters])] of a profile in text form"""
    lines, out, i = [l for l in text.split("\n") if l and l[0] not in "#:"], [], 0
    while i + 2 < len(lines):
        n = int(lines[i + 2])
        out.append((lines[i], int(lines[i + 1]), [int(x) for x in lines[i + 3:i + 3 + n]]))
        i += 3 + n
    return out


def terms(expr):
    """{counter: factor} of an expression like ((#0 - #1) - #2)"""
    out, sign, stack = collections.Counter(), 1, []
    for t in re.findall(r"#\d+|[()+-]|\d+", expr):
        if t == "(":
            stack.append(sign)
        elif t == ")":
            stack.pop()
            sign = stack[-1] if stack else 1
        elif t in "+-":
            sign = (stack[-1] if stack else 1) * (1 if t == "+" else -1)
        elif t[0] == "#":
            out[int(t[1:])] += sign
    return out


def value(expr, c):
    return max(0, sum(c[k] * f for k, f in terms(expr).items() if k < len(c)))


def line_map(old, new, memo={}):
    """{line of the new file: (line of the old one, how far its indentation moved)}"""
    if (old, new) not in memo:
        read = lambda p: open(p, encoding="utf-8", errors="replace").read().split("\n") if os.path.exists(p) else []
        a, b, out = read(old), read(new), {}
        for i, j, n in difflib.SequenceMatcher(None, [x.strip() for x in a], [x.strip() for x in b], autojunk=False).get_matching_blocks():
            for k in range(n):
                shift = (len(b[j + k]) - len(b[j + k].lstrip())) - (len(a[i + k]) - len(a[i + k].lstrip()))
                out[j + k + 1] = (i + k + 1, shift)
        memo[old, new] = out
    return memo[old, new]


def carried(new, old, counters):
    """(counters for the new function, how many of them are guesses)"""
    h, n, src, regions = new
    _, _, old_src, old_regions = old
    lines, known, facts = line_map(old_src, src), {0: counters[0]}, []
    by = {(k, a): e for k, a, b, e in old_regions}
    for kind, a, b, expr in regions:
        at = lines.get(a[0])
        e = by.get((kind, (at[0], a[1] - at[1]))) if at else None
        if e is not None:
            facts.append((terms(expr), value(e, counters)))
    for _ in range(n + 2):                                  # (what one unknown is left of can be solved)
        for t, v in facts:
            left = [k for k in t if t[k] and k not in known]
            if len(left) == 1 and abs(t[left[0]]) == 1:
                known[left[0]] = max(0, (v - sum(f * known[k] for k, f in t.items() if k in known)) * t[left[0]])
    guessed = 0
    for kind, a, b, expr in sorted(regions, key=lambda r: (r[1], (-r[2][0], -r[2][1]))):      # (from outside in)
        m = re.fullmatch(r"#(\d+)", expr)
        if m and int(m[1]) not in known:
            around = [r for r in regions if r[0] == "Code" and r[1] <= a and b <= r[2] and r[3] != expr and all(k in known for k in terms(r[3]))]
            outer = min(around, key=lambda r: (r[2][0] - r[1][0], r[2][1] - r[1][1])) if around else None
            known[int(m[1])] = value(outer[3], [known.get(k, 0) for k in range(n)]) // 2 if outer else counters[0] // 2
            guessed += 1
    for k in range(n):
        if k not in known:
            known[k], guessed = counters[0] // 2, guessed + 1
    return [known[k] for k in range(n)], guessed


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("files", nargs="+"), p.add_argument("--old", required=True), p.add_argument("--new", required=True), p.add_argument("--profile", required=True)
    p.add_argument("--out", required=True), p.add_argument("--clang"), p.add_argument("--profdata", default="llvm-profdata"), p.add_argument("--work"), p.add_argument("--report", action="store_true")
    a = p.parse_args()
    work = a.work or tempfile.mkdtemp(prefix="carry_")
    os.makedirs(work, exist_ok=True)
    prof = collections.defaultdict(list)
    for name, h, c in records(run([a.profdata, "merge", "--text", a.profile, "-o", "-"])):
        prof[name].append((h, c))
    plain = lambda name: re.sub(r"\$_\d+", "$_", name)
    by_plain = collections.defaultdict(list)
    for name, rs in prof.items():
        if "$_" in name:
            by_plain[plain(name)] += [(h, c) for h, c in rs]
    made, said, count = {}, [], collections.Counter()
    for file in a.files:
        old, new = look(a.old, file, a.clang, work, "old"), look(a.new, file, a.clang, work, "new")
        for name, f in new.items():
            fits = [c for h, c in prof.get(name, []) if h == f[0] and len(c) == f[1]]
            if fits:
                count["fit as they are"] += 1
                continue
            moved = [c for h, c in by_plain.get(plain(name), []) if h == f[0] and len(c) == f[1]] if "$_" in name else []
            if moved:
                made[name], count["lambdas under another number"] = (f[0], moved[0]), count["lambdas under another number"] + 1
                continue
            of = next((k for k in [name] + [o for o in old if plain(o) == plain(name)] if k in old and any(h == old[k][0] and len(c) == old[k][1] for h, c in prof.get(k, []))), None)
            if of:
                c = next(c for h, c in prof[of] if h == old[of][0] and len(c) == old[of][1])
                got, guessed = carried(f, old[of], c)
                made[name], count["solved by their regions"] = (f[0], got), count["solved by their regions"] + 1
                said.append((max(got), name, guessed, f[1]))
            else:
                count["without any record"] += 1
                said.append((-1, name, f[1], f[1]))
    text = os.path.join(work, "carried.proftext")
    with open(text, "w", encoding="utf-8", newline="\n") as f:
        f.write(":fe\n")
        for name, rs in prof.items():
            for h, c in rs:
                if name not in made:
                    f.write("%s\n%d\n%d\n%s\n\n" % (name, h, len(c), "\n".join(map(str, c))))
        for name, (h, c) in made.items():
            f.write("%s\n%d\n%d\n%s\n\n" % (name, h, len(c), "\n".join(map(str, c))))
    run([a.profdata, "merge", text, "-o", a.out])
    print("%s: functions %s" % (a.out, ", ".join("%s %d" % x for x in count.most_common())))
    if a.report:
        tool = next((t for t in ("llvm-cxxfilt", "c++filt") if shutil.which(t)), None)
        nice = lambda s: subprocess.run([tool], input=re.sub(r"^[^:;]*[:;]", "", s), capture_output=True, text=True).stdout.strip()[:110] if tool else s[:110]
        for top, name, guessed, n in sorted(said, key=lambda x: -x[0])[:40]:
            print("  %14s  %3d of %3d counters guessed  %s" % ("no record" if top < 0 else top, guessed, n, nice(name)))


if __name__ == "__main__":
    main()
