#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""A stamp over the files that decide what stored data looks like, pinned, so that it never changes by accident.

    stamp.py show  <list.txt>              prints the stamp
    stamp.py pin   <list.txt> <pin.txt>    writes it (only when everybody agrees that all users translate again)
    stamp.py check <list.txt> <pin.txt>    exit 1 and the changed files' names if it is another one

list.txt: a file, a folder (all below it) or a glob a line, relative to the list's own folder; # begins a comment.
The stamp is a hash over names and contents with \\r\\n read as \\n, so a checkout on another system gives the same one.
"""
import glob, hashlib, os, sys


def files(listing):
    top, out = os.path.dirname(os.path.abspath(listing)), set()
    for line in open(listing, encoding="utf-8"):
        line = line.split("#")[0].strip()
        if not line:
            continue
        hits = glob.glob(os.path.join(top, line), recursive=True)
        if not hits:
            sys.exit("%s: nothing at %s" % (listing, line))
        for h in hits:
            if os.path.isdir(h):
                out |= {os.path.join(d, f) for d, ds, fs in os.walk(h) for f in fs if "__pycache__" not in d}
            else:
                out.add(h)
    return top, sorted(out)


def stamp(listing):
    top, names = files(listing)
    each = {os.path.relpath(n, top).replace(os.sep, "/"): hashlib.sha256(open(n, "rb").read().replace(b"\r\n", b"\n")).hexdigest() for n in names}
    whole = hashlib.sha256("".join("%s %s\n" % (n, each[n]) for n in sorted(each)).encode()).hexdigest()[:16]
    return whole, each


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("show", "pin", "check") or (sys.argv[1] != "show" and len(sys.argv) < 4):
        sys.exit(__doc__)
    whole, each = stamp(sys.argv[2])
    if sys.argv[1] == "show":
        print(whole, "over", len(each), "files")
    elif sys.argv[1] == "pin":
        with open(sys.argv[3], "w", encoding="utf-8", newline="\n") as f:
            f.write(whole + "\n" + "".join("%s %s\n" % (each[n], n) for n in sorted(each)))
        print("pinned", whole)
    else:
        lines = open(sys.argv[3], encoding="utf-8").read().split("\n")
        old = dict(reversed(l.split(" ", 1)) for l in lines[1:] if " " in l)
        if lines[0].strip() == whole:
            print("stamp", whole, "as pinned")
            return
        print("STAMP CHANGED: %s, pinned is %s. Every user would translate all shaders again." % (whole, lines[0].strip()))
        for n in sorted(set(old) | set(each)):
            if old.get(n) != each.get(n):
                print("  ", "new    " if n not in old else "gone   " if n not in each else "changed", n)
        sys.exit(1)


if __name__ == "__main__":
    main()
