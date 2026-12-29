#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""All chapters in one file, for assistants that take an upload but cannot open a folder.

    bundle.py <framework folder> <out.md> [--check]

AGENTS.md first, then the chapters in their order, then the reference tables, links between them turned into chapter names. --check: exit 1 if the file is not what it would write
(run by tests/run_all.sh, so that it never goes stale).
"""
import os, re, sys


def main():
    args = [a for a in sys.argv[1:] if a != "--check"]
    if len(args) != 2:
        sys.exit(__doc__)
    root, out = args
    pages = ["AGENTS.md"] + [d + "/" + f for d in ("docs", "reference") for f in sorted(os.listdir(os.path.join(root, d))) if f.endswith(".md")]
    parts = ["<!-- Docs and reference of arm64_drake-to-x86_oberon-framework in one file (Apache-2.0), made by tools/docs/bundle.py. Change the chapters, not this. -->"]
    for p in pages:
        text = open(os.path.join(root, p), encoding="utf-8").read().replace("\r\n", "\n").strip()
        text = re.sub(r"\[([^\]]+)\]\((?!https?:)[^)]+\)", r"\1", text)      # (links inside the folder lead nowhere from here)
        parts.append("<!-- file: %s -->\n%s" % (p, text))
    whole = "\n\n---\n\n".join(parts) + "\n"
    if "--check" in sys.argv:
        same = os.path.exists(out) and open(out, encoding="utf-8", newline="").read() == whole
        print("%s is %s" % (out, "up to date" if same else "NOT up to date: run bundle.py"))
        sys.exit(not same)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(whole)
    print("%s: %d pages, %d words" % (out, len(pages), len(whole.split())))


if __name__ == "__main__":
    main()
