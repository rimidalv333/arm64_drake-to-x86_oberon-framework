#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Who a frame waits for, moment by moment, from samples taken of all threads at the same moments (examples/sampler/).

    timeline.py <samples.txt> <program.elf> --main REGEX [--jobs REGEX] [--render REGEX] [--idle REGEX] [--place N] [--slices N] [--top N]

--main: the thread whose frame is looked at (it calls sampler_mark(0) at the frame's end). --jobs: its workers. --render: the replay.
--idle: functions that mean "waiting" when a thread sits in a system library below them.
Prints how long each thread works in a frame; the frame in slices, and in each what main and render do and how many workers are busy; and, while
main waits, where the one thread was that alone still worked. That list *is* the critical path: shorten its first line, nothing else.
"""
import argparse, collections, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import samples

DIGIT = {c: i for i, c in enumerate("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+-")}
IDLE = r"wait|futex|sleep|Sleep|yield|cond_|_cv_|semaphore|epoll|poll$|recv|read$"


def codes(s):
    return [DIGIT[s[i]] << 12 | DIGIT[s[i + 1]] << 6 | DIGIT[s[i + 2]] for i in range(0, len(s) - 2, 3)]


def load(path):
    """{place: {ticks, ms, threads: {name: {lines: [(near, far)], at: [line of each moment, 1 the first, 0 none]}}, marks: {n: [...]}}}"""
    out, p = collections.OrderedDict(), None
    for l in open(path, encoding="utf-8", errors="replace"):
        w = l.split()
        if not w:
            continue
        if w[0] == "#":
            p = out[int(w[-1])] = dict(ticks=0, ms=0.0, threads=collections.OrderedDict(), marks={})
        elif w[0] == "~d":
            p["ticks"], p["ms"] = int(w[1]), float(w[2])
        elif w[0] == "~t":
            p["threads"].setdefault(w[1], dict(lines=[], at=[]))["at"] = codes(w[2]) if len(w) > 2 else []
        elif w[0] == "~m":
            p["marks"][int(w[1])] = codes(w[2]) if len(w) > 2 else []
        elif l[0].isdigit():
            near, _, far = l.partition("|")
            n = near.split()
            p["threads"].setdefault(n[1], dict(lines=[], at=[]))["lines"].append(([int(x, 16) for x in n[2:]], [int(x, 16) for x in far.split()]))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("samples"), p.add_argument("elf"), p.add_argument("--main", required=True), p.add_argument("--jobs", default="$^"), p.add_argument("--render", default="$^")
    p.add_argument("--idle", default=IDLE), p.add_argument("--place", type=int), p.add_argument("--slices", type=int, default=20), p.add_argument("--top", type=int, default=12)
    a = p.parse_args()
    places, names, idle = load(a.samples), samples.Names(a.elf), re.compile(a.idle)
    names.learn({x for d in places.values() for t in d["threads"].values() for near, far in t["lines"] for x in near + far})
    for place, d in places.items():
        if a.place is not None and place != a.place or not d["ticks"]:
            continue
        ticks, ms, signal = d["ticks"], d["ms"] / d["ticks"], d["marks"].get(0, [])
        cuts = [k for k in range(1, len(signal)) if signal[k] != signal[k - 1]]
        frames = max(0, len(cuts) - 1)
        if not frames:
            print("place %d: no frame marks (sampler_mark(0) at the end of the main thread's frame)" % place)
            continue
        frame_ms = (cuts[-1] - cuts[0]) * ms / frames
        print("\n==== place %d: %d moments of %.2f ms, %d frames of %.2f ms" % (place, ticks, ms, frames, frame_ms))
        kinds = {}                                  # thread -> for each line (works?, where)
        for t, x in d["threads"].items():
            rows = [None]
            for near, far in x["lines"]:
                chain = [n for n in map(names.of, near) if n]
                ours = [n for n in chain if n[0] != "("]
                system = near[0] == 0xffffffff
                waits = bool(ours and system and idle.search(ours[0]) or ours and idle.search(ours[0]) and not system or system and not ours)
                if system and ours and not waits:   # (in a library called by a function that is not named like a wait: a condition variable's wait, a lock?)
                    waits = len(chain) > 1 and chain[1][0] == "("
                rows.append((not waits, " < ".join(ours[:3]) or "(system)"))
            kinds[t] = rows
            got = [v for v in x["at"] if v]
            work = sum(rows[v][0] for v in got) / max(len(got), 1)
            print("  %-22s works %6.2f ms a frame, seen in %3.0f %% of the moments" % (t, work * frame_ms, 100 * len(got) / ticks))

        def state(t, k):
            at = d["threads"][t]["at"]
            v = at[k] if k < len(at) else 0
            return kinds[t][v] if v else None
        pick = lambda rx: [t for t in kinds if re.search(rx, t)]
        main_, jobs, render = (pick(a.main) or [None])[0], pick(a.jobs), (pick(a.render) or [None])[0]
        if not main_:
            sys.exit("no thread matches --main; there are: " + ", ".join(kinds))
        where = [None] * ticks
        for i in range(frames):
            for k in range(cuts[i], cuts[i + 1]):
                where[k] = (k - cuts[i]) * a.slices // (cuts[i + 1] - cuts[i])
        for s in range(a.slices):
            ks, cells = [k for k in range(ticks) if where[k] == s], []
            for t in filter(None, (main_, render)):
                c = collections.Counter(("" if r[0] else "waits: ") + r[1].split(" < ")[0] for k in ks if (r := state(t, k)))
                n = sum(c.values()) or 1
                cells.append("%s: " % t[:12] + "; ".join("%d%% %s" % (100 * v // n, x[:44]) for x, v in c.most_common(2)))
            busy = sum(1 for k in ks for t in jobs if (r := state(t, k)) and r[0]) / max(len(ks), 1)
            print("  %5.1f ms  workers busy %3.1f | " % (s * frame_ms / a.slices, busy) + " | ".join(cells))
        alone, waited = collections.Counter(), 0
        for k in range(cuts[0], cuts[-1]):
            r = state(main_, k)
            if not r or r[0]:
                continue
            waited += 1
            at = [t for t in kinds if t != main_ and (q := state(t, k)) and q[0]]
            alone[at[0] + ": " + state(at[0], k)[1] if len(at) == 1 else "(%s other threads at work)" % ("no" if not at else "several")] += 1
        print("  %s waits %.2f ms a frame. Meanwhile, alone at work:" % (main_, waited * ms / frames))
        for x, v in alone.most_common(a.top):
            print("    %6.3f ms  %s" % (v * ms / frames, x[:200]))


if __name__ == "__main__":
    main()
