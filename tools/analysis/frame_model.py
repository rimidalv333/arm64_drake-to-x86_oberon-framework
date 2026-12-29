#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""What would it give? A frame's stages played through on paper, before anybody spends a week on one of them. (docs/09)

    frame_model.py --game 10 --replay 9 --gpu 12 [--gpu-start 3] [--idle 1.5] [--shake 0.08] [--hz 59.94]
    frame_model.py --game 10 --draws 2500 --us 4.4 --fixed 1.2 --gpu 12

--game: the title's frame on its own threads, longest chain, in ms. --replay (or --draws, --us, --fixed): the replay's. --gpu: the GPU's work.
--gpu-start: how long after the replay began the GPU gets its first work (the first part). --idle: the title's work that must have the GPU idle.
--shake: how much a stage's time varies (0.08: 8 %).
Three structures: game, replay and GPU one after the other; the title records the next frame while this one is replayed, but waits until the GPU
is done with it; the same with two frames in flight, as the title does on its own console. For each: fps without and with a screen, and what
one millisecond less in each stage would give.
A model: it knows no caches, no locks, no power budget. Use it to rank ideas, then measure.
"""
import argparse, random, statistics as st

ORDER = ("one after the other", "overlapped, one frame in flight", "overlapped, two in flight")


def play(kind, game, replay, gpu, start, idle, shake, hz, frames=4000, seed=1):
    """mean ms between frames shown"""
    r = random.Random(seed)
    v = lambda x: max(0.05, x * (1 + r.gauss(0, shake)))
    game_free = replay_free = gpu_free = 0.0            # (when each of the three can begin its next frame)
    done, shown, step = [0.0, 0.0], [], 1000 / hz if hz else 0
    for _ in range(frames):
        g, p, u, i = v(game), v(replay), v(gpu), v(idle)
        if kind == ORDER[0]:                            # the title, then the replay, then the GPU's end is waited for
            begin = max(game_free, done[-1])
            r0 = begin + i + g
            game_free = r0 + p
        elif kind == ORDER[1]:                          # the title records the next frame while this one is replayed, then waits for the GPU
            begin = game_free
            r0 = max(begin + i + g, replay_free, done[-1])
            game_free = r0
        else:                                           # and it waits for the GPU only with the frame before the last
            begin = max(game_free, done[-2])
            r0 = max(begin + i + g, replay_free)
            game_free = r0
        replay_free = r0 + p
        gpu_free = max(max(r0 + min(start, p), gpu_free) + u, replay_free + 0.3)
        done = [done[-1], gpu_free]
        at = gpu_free if not step else (int(gpu_free / step) + 1) * step
        shown.append(max(at, shown[-1] + step) if shown else at)
    return st.mean(b - a for a, b in zip(shown[200:], shown[201:]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--game", type=float, required=True), p.add_argument("--replay", type=float), p.add_argument("--draws", type=float), p.add_argument("--us", type=float, default=4.4)
    p.add_argument("--fixed", type=float, default=1.2), p.add_argument("--gpu", type=float, required=True), p.add_argument("--gpu-start", type=float, default=3)
    p.add_argument("--idle", type=float, default=1.0), p.add_argument("--shake", type=float, default=0.08), p.add_argument("--hz", type=float, default=59.94)
    a = p.parse_args()
    if a.replay is None:
        if a.draws is None:
            p.error("--replay or --draws")
        a.replay = a.fixed + a.draws * a.us / 1000
    print("game %.1f, replay %.1f, GPU %.1f ms" % (a.game, a.replay, a.gpu))
    print("%-32s %9s %9s   one ms less in: %7s %7s %7s" % ("", "free fps", "on screen", "game", "replay", "GPU"))
    for kind in ORDER:
        run = lambda g=0, r=0, u=0, hz=0: 1000 / play(kind, a.game - g, a.replay - r, a.gpu - u, a.gpu_start, a.idle, a.shake, hz)
        free = run()
        print("%-32s %9.1f %9.1f   %15s %+7.1f %+7.1f %+7.1f" % (kind, free, run(hz=a.hz), "", run(g=1) - free, run(r=1) - free, run(u=1) - free))


if __name__ == "__main__":
    main()
