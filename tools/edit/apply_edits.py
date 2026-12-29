#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact-text edits that refuse to guess.

    apply_edits.py <edits.json> [--root DIR] [--dry-run] [--backup DIR]

edits.json is either
    [{"file": "src/a.cpp", "old": "text", "new": "text", "count": 1}, ...]
or, for one file,
    {"file": "src/a.cpp", "edits": [["old", "new"], ...]}

Every old text must occur exactly `count` times (default 1). If one does not, nothing at all is written. Line endings are kept as
they are: a file with \\r\\n is matched as if it had \\n, and written back with \\r\\n. With --backup, each touched file is copied there first.
Why: an assistant that rewrites a whole file loses other people's changes; one that edits by line number hits the wrong place.
"""
import argparse, json, os, shutil, sys


def load(path):
    """[(file, old, new, count)] of an edits file"""
    data, out = json.load(open(path, encoding="utf-8")), []
    if isinstance(data, dict):
        data = [{"file": data["file"], "old": o, "new": n} for o, n in data["edits"]]
    for e in data:
        out.append((e["file"], e["old"], e["new"], int(e.get("count", 1))))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("edits"), p.add_argument("--root", default="."), p.add_argument("--dry-run", action="store_true"), p.add_argument("--backup")
    a = p.parse_args()
    texts, crlf, wrong = {}, {}, []
    for file, old, new, count in load(a.edits):
        if file not in texts:
            with open(os.path.join(a.root, file), encoding="utf-8", newline="") as f:
                raw = f.read()
            crlf[file] = raw.count("\r\n") > raw.count("\n") // 2
            texts[file] = raw.replace("\r\n", "\n") if crlf[file] else raw
        old, new = old.replace("\r\n", "\n"), new.replace("\r\n", "\n")
        found = texts[file].count(old)
        if found != count:
            wrong.append("%s: %d places instead of %d for %r" % (file, found, count, old[:90]))
            continue
        texts[file] = texts[file].replace(old, new)
    if wrong:
        sys.exit("nothing written:\n  " + "\n  ".join(wrong))
    for file, text in texts.items():
        path = os.path.join(a.root, file)
        if a.dry_run:
            print("would change", file)
            continue
        if a.backup:
            to = os.path.join(a.backup, file)
            os.makedirs(os.path.dirname(to) or ".", exist_ok=True)
            if not os.path.exists(to):
                shutil.copy2(path, to)
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(text.replace("\n", "\r\n") if crlf[file] else text)
        print("changed", file)


if __name__ == "__main__":
    main()
