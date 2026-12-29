#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""links.py <folder>: every link between the Markdown files of a folder, and every #heading they point at, is there. Also `paths/in/backticks` that name a
file or folder of the tree by its first part. Links to the web are listed with --web, not opened."""
import os, re, sys

if len(sys.argv) < 2:
    sys.exit(__doc__)
root, bad, web = sys.argv[1], 0, set()


def anchor(h):
    h = re.sub(r"`([^`]*)`", r"\1", re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", h)).strip().lower()
    return re.sub(r"[^\w\- ]", "", h).replace(" ", "-")


pages = [os.path.join(d, f) for d, ds, fs in os.walk(root) if ".git" not in d.split(os.sep) for f in fs if f.endswith(".md")]
heads = {}
for p in pages:
    text, seen, fence = open(p, encoding="utf-8").read(), {}, False
    out = set()
    for l in text.split("\n"):
        if l.lstrip().startswith("```"):
            fence = not fence
        m = re.match(r"#{1,6}\s+(.*)", l)
        if m and not fence:
            a = anchor(m[1])
            out.add(a if a not in seen else "%s-%d" % (a, seen[a]))
            seen[a] = seen.get(a, 0) + 1
    heads[os.path.normpath(p)] = out | set(re.findall(r'<a (?:id|name)="([^"]+)"', text))
tops = {x for x in os.listdir(root) if os.path.isdir(os.path.join(root, x)) and not x.startswith(".")}
for p in pages:
    text = re.sub(r"```.*?```", lambda m: "\n" * m.group(0).count("\n"), open(p, encoding="utf-8").read(), flags=re.S)
    for m in re.finditer(r"\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)", text):
        to, line = m[1], text.count("\n", 0, m.start()) + 1
        if re.match(r"[a-z]+:", to):
            web.add(to)
            continue
        path, _, tag = to.partition("#")
        full = os.path.normpath(os.path.join(os.path.dirname(p), path)) if path else os.path.normpath(p)
        if not os.path.exists(full):
            print("%s:%d: no such file: %s" % (os.path.relpath(p, root), line, to))
            bad += 1
        elif tag and full in heads and tag not in heads[full]:
            print("%s:%d: no such heading: %s" % (os.path.relpath(p, root), line, to))
            bad += 1
    for m in re.finditer(r"`([A-Za-z0-9_][\w./-]*/[\w./-]*)`", text):
        if m[1].split("/")[0] in tops and "<" not in m[1] and not os.path.exists(os.path.join(root, m[1])):
            print("%s:%d: names %s, which is not there" % (os.path.relpath(p, root), text.count("\n", 0, m.start()) + 1, m[1]))
            bad += 1
if "--web" in sys.argv:
    print("\n".join(sorted(web)))
print("%d pages, %d problems, %d links to the web" % (len(pages), bad, len(web)))
sys.exit(bool(bad))
