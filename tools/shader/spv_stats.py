#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Where the instructions of many SPIR-V modules are. Read before optimising: ten programs usually hold most of the cost.

    spv_stats.py <file.spv or folder> ... [--weights uses.txt] [--top N] [--csv out.csv]

For each module: stage, instructions *as written out* (a function called ten times counts ten times, as the driver inlines it), loads from
buffers and through raw pointers, image reads, integer sign flips on float bits (free as a float negate), loops, entry points.
--weights: lines "<file name without .spv> <draws a frame>": then the list is sorted by instructions x draws.
"""
import argparse, collections, csv, os, struct

STAGE = {0: "vertex", 1: "tess control", 2: "tess eval", 3: "geometry", 4: "pixel", 5: "compute", 5267: "task NV", 5268: "mesh NV", 5364: "task", 5365: "mesh"}
NO_COST = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 14, 15, 16, 17, 54, 55, 56, 71, 72, 73, 74, 75, 245, 246, 247, 248, 317, 331, 332, 5632, 5633} | set(range(19, 49)) | {50, 51, 52, 59}
OP = {61: "load", 62: "store", 57: "call", 87: "sample", 95: "fetch", 88: "sample", 96: "gather", 97: "gather", 98: "image read", 99: "image write", 224: "barrier"}


def read(path):
    data = open(path, "rb").read()
    if len(data) < 20 or len(data) % 4 or struct.unpack_from("<I", data)[0] != 0x07230203:
        return None
    w = struct.unpack("<%dI" % (len(data) // 4), data)
    r = {"stage": "?", "names": [], "words": len(w)}
    types, const, cls, at = {}, {}, {}, 5
    fns, cur = {}, None                   # {function: Counter}, calls in "calls"
    entry = []
    while at < len(w):
        n, op = w[at] >> 16, w[at] & 0xffff
        if not n:
            return None
        a = w[at + 1:at + n]
        if op == 15:
            r["stage"] = STAGE.get(a[0], str(a[0]))
            entry.append(a[1])
        elif op == 32:
            types[a[0]] = a[1]                      # pointer type -> storage class
        elif op == 43 and len(a) == 3:
            const[a[1]] = a[2]
        elif op == 54:
            cur = fns[a[1]] = collections.Counter()
            cur["calls"] = collections.Counter()
        elif cur is not None:
            if op == 57:
                cur["calls"][a[2]] += 1
            if op not in NO_COST:
                cur["all"] += 1
            if op in OP:
                cur[OP[op]] += 1
            if op == 246:
                cur["loop"] += 1
            if op in (65, 66, 67, 124, 120) and len(a) > 1:
                cls[a[1]] = types.get(a[0])
            if op == 61 and cls.get(a[2]) == 5349:
                cur["pointer load"] += 1
            if op == 198 and 0x80000000 in (const.get(a[2]), const.get(a[3])):
                cur["sign flip"] += 1
        at += n

    def whole(f, deep=0):
        t = collections.Counter()
        if f not in fns or deep > 40:
            return t
        for k, v in fns[f].items():
            if k != "calls":
                t[k] += v
        for g, times in fns[f]["calls"].items():
            for k, v in whole(g, deep + 1).items():
                t[k] += v * times
        return t
    r["count"] = whole(entry[0]) if entry else collections.Counter()
    r["functions"] = len(fns)
    return r


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("paths", nargs="+"), p.add_argument("--weights"), p.add_argument("--top", type=int, default=30), p.add_argument("--csv")
    a = p.parse_args()
    names = []
    for x in a.paths:
        names += [os.path.join(d, f) for d, _, fs in os.walk(x) for f in fs if f.endswith(".spv")] if os.path.isdir(x) else [x]
    weight = {}
    if a.weights:
        for l in open(a.weights, encoding="utf-8"):
            t = l.split()
            if len(t) >= 2:
                weight[t[0]] = float(t[1])
    rows = []
    for n in sorted(names):
        r = read(n)
        if not r:
            print(n + ": not a SPIR-V module")
            continue
        key = os.path.splitext(os.path.basename(n))[0]
        c = r["count"]
        rows.append(dict(name=key, stage=r["stage"], instructions=c["all"], draws=weight.get(key, 1 if not weight else 0), load=c["load"], pointer=c["pointer load"],
                         sample=c["sample"] + c["fetch"] + c["gather"], image=c["image read"] + c["image write"], flips=c["sign flip"], loops=c["loop"]))
    rows.sort(key=lambda r: -r["instructions"] * r["draws"])
    total = sum(r["instructions"] * r["draws"] for r in rows) or 1
    print("%d modules, %d instructions%s" % (len(rows), sum(r["instructions"] for r in rows), ", sorted by instructions x draws" if weight else ""))
    print("%-28s %-9s %9s %7s %6s %6s %7s %6s %6s %6s  %s" % ("module", "stage", "instr.", "draws", "loads", "ptr", "samples", "image", "flips", "loops", "share so far"))
    so_far = 0
    for r in rows[:a.top]:
        so_far += r["instructions"] * r["draws"]
        print("%-28s %-9s %9d %7g %6d %6d %7d %6d %6d %6d  %5.1f %%" % (r["name"][:28], r["stage"], r["instructions"], r["draws"], r["load"], r["pointer"], r["sample"], r["image"], r["flips"], r["loops"], 100 * so_far / total))
    if a.csv and rows:
        with open(a.csv, "w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, rows[0].keys())
            w.writeheader(), w.writerows(rows)


if __name__ == "__main__":
    main()
