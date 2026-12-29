#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explicit source lists, so that files left over from an older version are never compiled.

    source_list.py write <folder> [<folder> ...]     writes <folder>/sources.txt from the files git tracks
    source_list.py check <folder> [<folder> ...]     fails if a list and git disagree (run it in the tests)
    source_list.py stray <folder> [<folder> ...]     names files on the disk that no list knows (no git needed: for the build)

In the build:   from source_list import listed;  for path in listed("src/render"): compile(path)
"""
import os, subprocess, sys

KINDS = (".c", ".cc", ".cpp", ".cxx", ".s", ".S")
NAME = "sources.txt"


def listed(folder):
    """the sources of a folder, by its list; a listed file that is missing is an error with a clear text"""
    with open(os.path.join(folder, NAME), encoding="utf-8") as f:
        names = [l.strip() for l in f if l.strip() and not l.startswith("#")]
    gone = [n for n in names if not os.path.exists(os.path.join(folder, n))]
    if gone:
        raise SystemExit("%s: %d listed files are missing (%s): unpack the archive again, into an empty folder" % (folder, len(gone), ", ".join(gone[:5])))
    return [os.path.join(folder, n) for n in names]


def stray(folder):
    """files of the folder that would have been compiled by a *.cpp, but are not in the list"""
    names = {os.path.relpath(p, folder).replace(os.sep, "/") for p in listed(folder)}
    subs = {os.path.dirname(n) for n in names} | {""}
    found = {os.path.join(s, f).replace(os.sep, "/") for s in subs for f in os.listdir(os.path.join(folder, s)) if f.endswith(KINDS)}
    return sorted(found - names)


def tracked(folder):
    r = subprocess.run(["git", "--no-optional-locks", "ls-files", "--", "."], capture_output=True, text=True, cwd=folder)
    if r.returncode:
        raise SystemExit(folder + ": not in a git repository")
    return sorted(n for n in r.stdout.splitlines() if n.endswith(KINDS) and os.path.exists(os.path.join(folder, n)))


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("write", "check", "stray"):
        sys.exit(__doc__)
    bad = 0
    for folder in sys.argv[2:]:
        if sys.argv[1] == "write":
            names = tracked(folder)
            with open(os.path.join(folder, NAME), "w", encoding="utf-8", newline="\n") as f:
                f.write("# every source the build compiles here (tools/build/source_list.py write)\n" + "".join(n + "\n" for n in names))
            print("%s: %d sources" % (folder, len(names)))
        elif sys.argv[1] == "check":
            have, want = {os.path.relpath(p, folder).replace(os.sep, "/") for p in listed(folder)}, set(tracked(folder))
            for n in sorted(want - have):
                print("%s: %s is tracked, but not in the list" % (folder, n))
            for n in sorted(have - want):
                print("%s: %s is in the list, but not tracked" % (folder, n))
            bad |= have != want
        else:
            left = stray(folder)
            if left:
                print("%s: %d files of another version left out: %s" % (folder, len(left), ", ".join(left[:8]) + (" ..." if len(left) > 8 else "")))
    sys.exit(bad)


if __name__ == "__main__":
    main()
