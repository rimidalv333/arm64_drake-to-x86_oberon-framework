#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One screen about a run on the console, from its log. With two logs or more: side by side, by draw count.

    run_summary.py <log> [<log> ...] [--target 60] [--min-draws 300] [--step 500] [--patterns patterns.json]

Never compare two runs by their average fps: people walk different ways. Compare the same draw counts. For each bucket: windows, fps, share of
windows at the target, replay time and time a draw, GPU time. Then what a draw costs (a line through all windows), where the replay's time
goes, slow frames by what held them, memory over the run, and lines that smell of trouble.
"""
import argparse, collections, json, os, re, statistics as st

HERE = os.path.dirname(os.path.abspath(__file__))


def load(path, pats):
    """the windows of a log: dicts with fps, draws, replay, phases, gpu, free; and the rest"""
    rx = {k: re.compile(v) for k, v in pats.items() if k != "_"}
    run = dict(path=path, windows=[], start="", slow=[], free=[], trouble=collections.Counter(), first={})
    cur = None
    for line in open(path, encoding="utf-8", errors="replace"):
        m = rx["window"].search(line)
        if m:
            cur = dict(fps=float(m["fps"]), draws=int(m["draws"]) + int(m["skipped"] or 0), presents=int(m["presents"]))
            run["windows"].append(cur)
            continue
        m = rx["replay"].search(line)
        if m:
            if cur is not None:
                cur["replay"] = float(m["replay"])
                cur["phases"] = {k.strip(): float(v) for k, v in rx["phase"].findall(m["phases"])}
            continue
        m = rx["gpu"].search(line)
        if m:
            if cur is not None:
                cur["gpu"] = float(m["gpu"])
            continue
        m = rx["memory"].search(line)
        if m:
            run["free"].append(int(m["free"]))
            continue
        m = rx["slow"].search(line)
        if m:
            parts = {k.strip(): float(v) for k, v in rx["part"].findall(m["parts"])}
            run["slow"].append((float(m["ms"]), parts))
            continue
        m = rx["start"].search(line)
        if m and not run["start"]:
            run["start"] = m["text"].strip()
        m = rx["trouble"].search(line)
        if m:
            run["trouble"][m[0]] += 1
            run["first"].setdefault(m[0], line.strip()[:160])
    return run


def med(v):
    return st.median(v) if v else None


def num(v, form="%.1f"):
    return form % v if v is not None else "-"


def bucket(run, lo, hi, good):
    w = [x for x in run["windows"] if lo <= x["draws"] < hi]
    if not w:
        return None
    replay = [x["replay"] for x in w if "replay" in x]
    each = [1000 * x["replay"] / x["draws"] for x in w if "replay" in x and x["draws"]]
    return dict(n=len(w), fps=st.mean(x["fps"] for x in w), low=min(x["fps"] for x in w), good=100 * sum(x["fps"] >= good for x in w) / len(w),
                replay=med(replay), us=med(each), gpu=med([x["gpu"] for x in w if "gpu" in x]))


def fit(points):
    """(fixed, a draw) of a line through (draws, ms)"""
    if len(points) < 8:
        return None
    mx, my = st.mean(p[0] for p in points), st.mean(p[1] for p in points)
    spread = sum((p[0] - mx) ** 2 for p in points)
    if spread < 1:
        return None
    b = sum((x - mx) * (y - my) for x, y in points) / spread
    return my - b * mx, b * 1000


def one(run, a, good, edges):
    play = [w for w in run["windows"] if w["draws"] >= a.min_draws]
    print("\n== %s" % run["path"])
    if run["start"]:
        print("   " + run["start"][:220])
    if not play:
        print("   no windows with %d draws or more" % a.min_draws)
        return
    fps = [w["fps"] for w in play]
    print("   %d windows in the world: %.1f fps on average, %.0f %% of them at %.1f or more, lowest %.1f" % (len(play), st.mean(fps), 100 * sum(f >= good for f in fps) / len(fps), good, min(fps)))
    print("   %-12s %5s %6s %6s %7s %9s %8s %7s" % ("draws", "n", "fps", "low", "on time", "replay ms", "us/draw", "GPU ms"))
    for lo, hi in edges:
        b = bucket(run, lo, hi, good)
        if b:
            print("   %-12s %5d %6.1f %6.1f %5.0f %% %9s %8s %7s" % ("%d-%d" % (lo, hi - 1) if hi < 1 << 29 else "%d+" % lo, b["n"], b["fps"], b["low"], b["good"], num(b["replay"]), num(b["us"], "%.2f"), num(b["gpu"])))
    line = fit([(w["draws"], w["replay"]) for w in play if "replay" in w])
    if line:
        print("   the replay: %.2f ms + %.2f us a draw: 60 fps up to about %d draws, if it were alone" % (line[0], line[1], max(0, (16.6 - line[0]) / max(line[1], 0.01) * 1000)))
    phases = collections.defaultdict(list)
    for w in play:
        for k, v in w.get("phases", {}).items():
            phases[k].append(v)
    if phases:
        print("   where its time goes (median ms): " + ", ".join("%s %.2f" % (k, st.median(v)) for k, v in sorted(phases.items(), key=lambda x: -st.median(x[1]))[:8]))
    both = [w for w in play if "replay" in w and "gpu" in w]
    if both:
        held = collections.Counter("GPU" if w["gpu"] > w["replay"] + 1 else "replay" if w["replay"] > w["gpu"] + 1 else "about even" for w in both if w["fps"] < good)
        if held:
            print("   windows under the target, the longer of the two: " + ", ".join("%s %d" % x for x in held.most_common()) + "  (neither near %.1f ms: look at the game's side)" % (1000 / a.target))
    if run["slow"]:
        why = collections.Counter(max(p, key=p.get) if p else "?" for _, p in run["slow"])
        print("   slow frames: %d, longest %.0f ms; most time in: %s" % (len(run["slow"]), max(s[0] for s in run["slow"]), ", ".join("%s %d" % x for x in why.most_common(5))))
    if run["free"]:
        f, third = run["free"], max(1, len(run["free"]) // 3)
        print("   free memory: lowest %d MiB, median %d; first third %d, last third %d%s" % (min(f), st.median(f), st.median(f[:third]), st.median(f[-third:]),
              "  <- sinks over the run" if len(f) > 8 and st.median(f[-third:]) < st.median(f[:third]) - 200 else ""))
    for k, n in run["trouble"].most_common(8):
        print("   ! %s x%d, first: %s" % (k, n, run["first"][k]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("logs", nargs="+"), p.add_argument("--target", type=float, default=60), p.add_argument("--min-draws", type=int, default=300)
    p.add_argument("--step", type=int, default=500), p.add_argument("--patterns", default=os.path.join(HERE, "patterns.json"))
    a = p.parse_args()
    pats = json.load(open(os.path.join(HERE, "patterns.json"), encoding="utf-8"))
    pats.update(json.load(open(a.patterns, encoding="utf-8")))
    good = a.target * 59.5 / 60
    runs = [load(l, pats) for l in a.logs]
    top = max([w["draws"] for r in runs for w in r["windows"]] or [0])
    edges = [(lo, lo + a.step) for lo in range(a.min_draws // a.step * a.step, min(top, 6000) + 1, a.step)]
    if edges:
        edges[-1] = (edges[-1][0], 1 << 30)
    for r in runs:
        one(r, a, good, edges)
    if len(runs) > 1:
        print("\n== side by side: fps (windows) | replay ms | GPU ms, at the same draw counts")
        print("   %-12s" % "draws" + "".join(" | %-28s" % os.path.basename(r["path"])[-28:] for r in runs))
        for lo, hi in edges:
            row = [bucket(r, lo, hi, good) for r in runs]
            if any(row):
                print("   %-12s" % ("%d+" % lo) + "".join(" | %-28s" % ("%5.1f (%d)  %5s  %5s" % (b["fps"], b["n"], num(b["replay"]), num(b["gpu"])) if b else "-") for b in row))
        print("   Under about 10 windows a cell says little.")


if __name__ == "__main__":
    main()
