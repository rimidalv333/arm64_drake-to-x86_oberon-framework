#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The functions worth full optimisation, from samples taken on the console (examples/sampler/). (docs/12, 12.5)

    hot_list.py <program.elf> <samples.txt> [<samples.txt> ...] [--match REGEX] [--cover 0.96] [--out hot.txt] [--with old_hot.txt]

Counts the samples *in* functions whose name matches --match (default: f_ and hex digits, the lifted ones), over all threads and files, and
takes the hottest until --cover of all is reached. --with tells how much of the time a list you already have covers, and what it misses: a list
taken over from another platform usually covers far less than people think. Take samples in several places; each file weighs the same.
"""
import argparse, collections, os, re, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "analysis"))
import samples


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("elf"), p.add_argument("samples", nargs="+"), p.add_argument("--match", default=r"^f_[0-9a-f]{6,16}")
    p.add_argument("--cover", type=float, default=0.96), p.add_argument("--out"), p.add_argument("--with", dest="have")
    a = p.parse_args()
    names, want, share = samples.Names(a.elf), re.compile(a.match), collections.Counter()
    for path in a.samples:
        c, outside = collections.Counter(), 0
        for _, _, n, near, _ in samples.lines(path):
            f = names.raw(near[0])
            m = want.match(f or "")
            if m:
                c[f] += n
            else:
                outside += n
        total = sum(c.values())
        print("%s: %d samples in %d such functions, %d elsewhere" % (path, total, len(c), outside))
        for f, n in c.items():
            share[f] += n / total / len(a.samples)
    if not share:
        sys.exit("no sample in a function that matches %s" % a.match)
    out, so_far = [], 0.0
    for f, s in share.most_common():
        if so_far >= a.cover:
            break
        out.append(f)
        so_far += s
    print("%d functions hold %.1f %% of the time (%d were seen at all)" % (len(out), 100 * so_far, len(share)))
    if a.have:
        old = {l.split()[0] for l in open(a.have, encoding="utf-8") if l.strip() and l[0] != "#"}
        print("%s: %d functions, %.1f %% of the time; the hottest it misses: %s" % (a.have, len(old), 100 * sum(s for f, s in share.items() if f in old), ", ".join(f for f, _ in share.most_common() if f not in old)[:300]))
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("".join("%s %.6f\n" % (x, share[x]) for x in out))
        print("written to", a.out)


if __name__ == "__main__":
    main()
