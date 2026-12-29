#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""What really differs between two builds: the compile lists of two trees side by side.

    compare_jobs.py <old compile_commands.json> <new compile_commands.json>

Names sources added, gone, with other flags and with other text. Good before a user waits for a build ("3 files compile, not 300"), and
when an update broke something nobody changed. Paths are compared relative to each tree's own top folder.
"""
import hashlib, json, os, shlex, sys


def jobs(db):
    out, top = {}, os.path.dirname(os.path.abspath(db))
    for e in json.load(open(db, encoding="utf-8")):
        folder = e.get("directory", top)
        path = os.path.normpath(os.path.join(folder, e["file"]))
        args, keep, skip = e.get("arguments") or shlex.split(e["command"]), [], False
        for x in args[1:]:
            if skip:
                skip = False
            elif x in ("-o", "-MF", "-MT"):
                skip = True
            else:
                keep.append(x.replace(top, "<top>"))
        try:
            digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
        except OSError:
            digest = "missing"
        out[os.path.relpath(path, top).replace(os.sep, "/")] = (keep, digest)
    return out


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    a, b = jobs(sys.argv[1]), jobs(sys.argv[2])
    flags = [k for k in sorted(set(a) & set(b)) if a[k][0] != b[k][0]]
    text = [k for k in sorted(set(a) & set(b)) if a[k][1] != b[k][1]]
    for what, names in (("only in the old", sorted(set(a) - set(b))), ("only in the new", sorted(set(b) - set(a))), ("other text", text), ("other flags", flags)):
        print("%s: %d" % (what, len(names)))
        for n in names[:40]:
            print("   ", n)
            if what == "other flags":
                x, y = set(a[n][0]), set(b[n][0])
                print("        - %s\n        + %s" % (" ".join(sorted(x - y))[:300], " ".join(sorted(y - x))[:300]))
    print("the same: %d (headers are not looked at: a changed header rebuilds what includes it)" % len([k for k in set(a) & set(b) if a[k] == b[k]]))


if __name__ == "__main__":
    main()
