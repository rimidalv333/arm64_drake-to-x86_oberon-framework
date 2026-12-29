#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Puts a prepared change into a working tree in one step that can be taken back. For assistants that work in a copy.

    safe_install.py plan    <changed copy> <tree> --out plan.json [--only GLOB ...]     compares both, writes what would change, with checksums
    safe_install.py install <changed copy> <tree> --plan plan.json --backup DIR          backs up, copies, checks every file; all or nothing
    safe_install.py restore <tree> --backup DIR                                          puts the old files back, new ones into DIR/new
    safe_install.py check   <tree> --plan plan.json                                      are the installed files still the ones that were tested?

It refuses if a file in the tree is not the one the plan was made against: somebody (the person, an editor, a build) changed it in between.
Files the change removes are moved into the backup, never deleted. Line ends and run bits stay as the copy has them.
"""
import argparse, fnmatch, hashlib, json, os, shutil, sys

SKIP = {".git", "__pycache__", "work", "dist", "deps"}


def digest(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest() if os.path.isfile(p) else None


def tree(root, only):
    out = {}
    for d, ds, fs in os.walk(root):
        ds[:] = sorted(x for x in ds if x not in SKIP)
        for f in fs:
            rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, "/")
            if not only or any(fnmatch.fnmatch(rel, g) for g in only):
                out[rel] = digest(os.path.join(d, f))
    return out


def put(src, dst):
    os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
    shutil.copyfile(src, dst)
    try:
        shutil.copymode(src, dst)
    except OSError:
        pass


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("mode", choices=("plan", "install", "restore", "check")), p.add_argument("paths", nargs="+"), p.add_argument("--plan"), p.add_argument("--out")
    p.add_argument("--backup"), p.add_argument("--only", action="append", default=[])
    a = p.parse_args()
    if a.mode == "plan":
        new, old = tree(a.paths[0], a.only), tree(a.paths[1], a.only)
        plan = {n: [old.get(n), new.get(n)] for n in sorted(set(new) | set(old)) if new.get(n) != old.get(n)}
        json.dump(plan, open(a.out or "plan.json", "w", encoding="utf-8"), indent=1)
        for n, (x, y) in plan.items():
            print("  %s %s" % ("new    " if not x else "removed" if not y else "changed", n))
        print("%d files. Look at the removed ones: they are gone from the copy" % len(plan))
        return
    if a.mode == "check":
        plan = json.load(open(a.plan, encoding="utf-8"))
        wrong = [n for n, (_, y) in plan.items() if digest(os.path.join(a.paths[0], n)) != y]
        print("%d files, %d not as planned%s" % (len(plan), len(wrong), ": " + ", ".join(wrong[:8]) if wrong else ""))
        sys.exit(bool(wrong))
    if a.mode == "restore":
        root, plan = a.paths[0], json.load(open(os.path.join(a.backup, "plan.json"), encoding="utf-8"))
        for n, (x, y) in plan.items():
            at = os.path.join(root, n)
            if os.path.exists(at) and digest(at) not in (x, y):
                put(at, os.path.join(a.backup, "changed_since", n))     # (somebody's later work: kept)
            if x:
                put(os.path.join(a.backup, "old", n), at)
            elif os.path.exists(at):
                to = os.path.join(a.backup, "new", n)
                os.makedirs(os.path.dirname(to), exist_ok=True)
                os.replace(at, to)
        print("%d files as before" % len(plan))
        return
    copy, root = a.paths
    plan = json.load(open(a.plan, encoding="utf-8"))
    wrong = [n for n, (x, y) in plan.items() if digest(os.path.join(root, n)) != x] + [n for n, (x, y) in plan.items() if digest(os.path.join(copy, n)) != y]
    if wrong:
        sys.exit("nothing done: not the files the plan was made for: " + ", ".join(wrong[:10]))
    if not a.backup or os.path.exists(os.path.join(a.backup, "plan.json")):
        sys.exit("--backup: a new folder, please")
    for n, (x, _) in plan.items():
        if x:
            put(os.path.join(root, n), os.path.join(a.backup, "old", n))
            if digest(os.path.join(a.backup, "old", n)) != x:
                sys.exit("nothing done: the backup of %s is not right" % n)
    os.makedirs(a.backup, exist_ok=True)
    json.dump(plan, open(os.path.join(a.backup, "plan.json"), "w", encoding="utf-8"), indent=1)
    done = []
    try:
        for n, (x, y) in plan.items():
            at = os.path.join(root, n)
            done.append(n)
            if y:
                put(os.path.join(copy, n), at)
                if digest(at) != y:
                    raise OSError("%s is not right after the copy" % n)
            else:
                to = os.path.join(a.backup, "removed", n)
                os.makedirs(os.path.dirname(to), exist_ok=True)
                os.replace(at, to)
    except OSError as e:
        for n in done:
            if plan[n][0]:
                put(os.path.join(a.backup, "old", n), os.path.join(root, n))
        sys.exit("taken back: %s" % e)
    print("%d files installed. Back: safe_install.py restore %s --backup %s" % (len(plan), root, a.backup))


if __name__ == "__main__":
    main()
