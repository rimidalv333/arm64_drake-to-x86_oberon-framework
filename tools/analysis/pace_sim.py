#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""A screen, a queue of finished pictures and a title with a frame cap: how even is it, and how late is each picture?

    pace_sim.py [--hz 59.94] [--cap 60] [--each 1] [--ahead 2] [--work 11] [--shake 1.5] [--late 0.01] [--late-ms 12] [--minutes 5]

--cap: the title's own frame limit (0: none). --each: refreshes a picture is meant to stay (2 for a locked 30). --ahead: finished pictures that may
wait for the screen when a frame begins (a swapchain of 4 pictures allows 2). --work, --shake: ms a frame takes, and how much that varies.
--late: share of frames that take --late-ms longer.
Try --cap 60, then --cap 59.94, then --cap 59.94 --ahead 1. A cap a thousandth too fast fills the queue, and a full queue never drains by itself:
every picture reaches the screen refreshes later than it had to. The average fps shows nothing of it; players call it "input lag".
"""
import argparse, collections, math, random


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--hz", type=float, default=59.94), p.add_argument("--cap", type=float, default=60), p.add_argument("--each", type=int, default=1)
    p.add_argument("--ahead", type=int, default=2), p.add_argument("--work", type=float, default=11), p.add_argument("--shake", type=float, default=1.5)
    p.add_argument("--late", type=float, default=0.01), p.add_argument("--late-ms", type=float, default=12), p.add_argument("--minutes", type=float, default=5)
    a = p.parse_args()
    r, refresh = random.Random(1), 1000 / a.hz
    period = 1000 / a.cap if a.cap else 0
    free, due, shown, starts = 0.0, 0.0, [], []
    for i in range(int(a.minutes * 60000 / (refresh * a.each))):
        begin = max(free, due)
        if len(shown) > a.ahead:
            begin = max(begin, shown[-1 - a.ahead])           # (the queue is full until that one is on the screen)
        due = begin + period if begin > due + period else due + period     # (the cap keeps its beat; far behind, it starts anew)
        free = begin + max(2, r.gauss(a.work, a.shake)) + (a.late_ms if r.random() < a.late else 0)
        at = math.ceil(free / refresh) * refresh
        shown.append(max(at, shown[-1] + refresh * a.each) if shown else at)
        starts.append(begin)
    half = len(shown) // 2                                     # (the second half: whatever builds up has built up)
    stay = collections.Counter(round((y - x) / refresh) for x, y in zip(shown[half:], shown[half + 1:]))
    delay = sorted(s - b for s, b in zip(shown[half:], starts[half:]))
    total = sum(stay.values())
    print("screen %.2f Hz, cap %.2f, meant to stay %d, %d may wait" % (a.hz, a.cap, a.each, a.ahead))
    print("  refreshes each picture stayed: " + ", ".join("%d: %.2f %%" % (k, 100 * v / total) for k, v in sorted(stay.items())))
    print("  from a frame's start to the screen: median %.1f ms, 95 %% %.1f, longest %.1f (the work itself: %.1f)" % (delay[len(delay) // 2], delay[int(len(delay) * .95)], delay[-1], a.work))


if __name__ == "__main__":
    main()
