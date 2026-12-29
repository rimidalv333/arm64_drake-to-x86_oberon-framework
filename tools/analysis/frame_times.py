#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pacing from a per-frame table (CSV with a header). Averages hide what people feel; this does not.

    frame_times.py <frames.csv> [--column ms] [--hz 59.94] [--limit 25] [--by reason]

One row a frame, one column with the milliseconds since the frame before (--column). Prints percentiles, how many refreshes of the screen each
frame stayed, every frame over --limit with its other columns, whether they come alone or in groups, and, with --by, their count by a column.
"""
import argparse, collections, csv, statistics as st, sys


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("csv"), p.add_argument("--column", default="ms"), p.add_argument("--hz", type=float, default=59.94)
    p.add_argument("--limit", type=float, default=25), p.add_argument("--by"), p.add_argument("--show", type=int, default=20)
    a = p.parse_args()
    rows = list(csv.DictReader(open(a.csv, encoding="utf-8", errors="replace", newline="")))
    if not rows or a.column not in rows[0]:
        sys.exit("no column %r; there are: %s" % (a.column, ", ".join(rows[0]) if rows else "none"))
    ms = [float(r[a.column] or 0) for r in rows]
    order, n = sorted(ms), len(ms)
    at = lambda q: order[min(n - 1, int(q * n))]
    total = sum(ms) / 1000
    print("%d frames, %.0f s, %.2f fps on average" % (n, total, n / total))
    print("ms: median %.2f, 90 %% %.2f, 99 %% %.2f, 99.9 %% %.2f, longest %.1f" % (st.median(ms), at(.9), at(.99), at(.999), order[-1]))
    print("fps of the slowest 1 %%: %.1f, of the slowest 0.1 %%: %.1f" % tuple(1000 / st.mean(order[-max(1, int(n * q)):]) for q in (.01, .001)))
    step = 1000 / a.hz
    held = collections.Counter(max(1, round(m / step)) for m in ms)
    print("refreshes of a %.2f Hz screen each stayed: " % a.hz + ", ".join("%d: %.2f %%" % (k, 100 * v / n) for k, v in sorted(held.items())[:8]))
    slow = [i for i, m in enumerate(ms) if m > a.limit]
    groups = sum(1 for i, k in enumerate(slow) if not i or k - slow[i - 1] > 30)
    print("over %g ms: %d frames in %d groups, one group every %.0f s" % (a.limit, len(slow), groups, total / groups) if slow else "none over %g ms" % a.limit)
    if a.by and slow:
        print("by %s: " % a.by + ", ".join("%s %d" % x for x in collections.Counter(rows[i].get(a.by) or "?" for i in slow).most_common(10)))
    for i in sorted(slow, key=lambda i: -ms[i])[:a.show]:
        print("  row %-7d %6.1f ms  " % (i + 1, ms[i]) + ", ".join("%s %s" % (k, v) for k, v in rows[i].items() if k != a.column and v)[:170])


if __name__ == "__main__":
    main()
