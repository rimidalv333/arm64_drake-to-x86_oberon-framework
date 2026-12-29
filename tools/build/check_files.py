#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compiles chosen files with the build's own flags, into a scratch folder. The build's objects stay untouched.

    check_files.py [--db compile_commands.json] [--syntax] [--jobs N] file.cpp other.c ...
    check_files.py --db compile_commands.json --changed        (the files git calls changed)

Needs a compile_commands.json (the usual format: "directory", "file", and "command" or "arguments"). Let your build write one: it is the
only way to check with the *same* flags. A header is checked through the sources that include it: name those.
"""
import argparse, concurrent.futures, json, os, shlex, subprocess, sys, tempfile, time


def commands(db):
    """{full path: (folder, argument list)}"""
    out = {}
    for e in json.load(open(db, encoding="utf-8")):
        folder = e.get("directory", os.path.dirname(os.path.abspath(db)))
        args = e.get("arguments") or shlex.split(e["command"])
        out[os.path.normpath(os.path.join(folder, e["file"]))] = (folder, list(args))
    return out


def for_check(args, out, syntax):
    """the same command, its result somewhere else"""
    keep, skip = [], False
    for x in args:
        if skip:
            skip = False
        elif x in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
        elif x.startswith("-o") and len(x) > 2 or x in ("-MD", "-MMD", "-MP"):
            pass
        else:
            keep.append(x)
    return keep + (["-fsyntax-only"] if syntax else ["-o", out])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("files", nargs="*"), p.add_argument("--db", default="compile_commands.json"), p.add_argument("--syntax", action="store_true")
    p.add_argument("--jobs", type=int, default=2), p.add_argument("--changed", action="store_true"), p.add_argument("--out")
    a = p.parse_args()
    db, want = commands(a.db), list(a.files)
    if a.changed:
        top = os.path.dirname(os.path.abspath(a.db))
        r = subprocess.run(["git", "--no-optional-locks", "status", "--porcelain", "-uall"], capture_output=True, text=True, cwd=top)
        want += [l[3:].split(" -> ")[-1].strip('"') for l in r.stdout.splitlines() if l[:2].strip() not in ("D", "")]
        want = [w for w in want if w.endswith((".c", ".cc", ".cpp", ".cxx", ".m", ".mm"))]
    jobs, missing = [], []
    for w in want:
        tail = "/" + os.path.normpath(w).replace(os.sep, "/").lstrip("/")
        hit = [k for k in db if k.replace(os.sep, "/").endswith(tail)]
        (jobs.extend(hit) if hit else missing.append(w))
    for w in missing:
        print("not in the build:", w)
    if not jobs:
        sys.exit("nothing to check")
    out = a.out or tempfile.mkdtemp(prefix="check_")
    os.makedirs(out, exist_ok=True)

    def one(k):
        folder, args = db[k]
        t = time.time()
        r = subprocess.run(for_check(args, os.path.join(out, os.path.basename(k) + ".o"), a.syntax), capture_output=True, text=True, cwd=folder)
        return k, r.returncode, r.stdout + r.stderr, time.time() - t
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for k, rc, said, secs in pool.map(one, sorted(set(jobs))):
            print("%s: %s (%.0f s)" % (os.path.relpath(k), "ok" if not rc else "FAILED %d" % rc, secs), flush=True)
            if said.strip():
                print(said[-5000:])
            bad |= rc != 0
    print("objects in", out) if not a.syntax else None
    sys.exit(bad)


if __name__ == "__main__":
    main()
