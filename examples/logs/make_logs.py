#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Writes the made-up logs of this folder, in the form of docs/13-testing.md. Nothing in them comes from a real run."""
import csv, os, random

HERE = os.path.dirname(os.path.abspath(__file__))


def log(name, seed, us, fixed, gpu0, start, sink, windows=240):
    r, frame, free = random.Random(seed), 0, 1900
    out = ["start: " + start]
    for k in range(windows):
        draws = int(max(60, r.choice([r.gauss(700, 150), r.gauss(1500, 250), r.gauss(2300, 300), r.gauss(3300, 400)])))
        replay, gpu, game = fixed + draws * us / 1000 + r.gauss(0, .25), gpu0 + draws * .0016 + r.gauss(0, .4), 9 + draws * .0011 + r.gauss(0, .4)
        fps = 1000 / max(16.68, replay, gpu, game) * (1 - abs(r.gauss(0, .002)))
        frame += 120
        out.append("vk: 120 presents, %.1f fps; a frame: %d draws (%d skipped), %d dispatches" % (fps, draws - 7, 7, 60 + draws // 40))
        out.append("vk: a frame's replay time (ms): submit %.2f, draw %.2f, commands %.2f, descriptors %.2f, queue submit 0.20, slot wait %.2f, present 0.05"
                   % (replay, replay * .62, replay * .17, replay * .09, max(0, gpu - replay) * .1))
        out.append("vk: GPU time %.2f ms a frame" % gpu)
        if k % 6 == 0:
            free = max(520, free - sink + r.gauss(0, 35))
            out.append("mem: %d MiB free, guest 5210, driver 2980, heap 1310, textures 1105, guard 0" % free)
        if r.random() < .05:
            what, ms = r.choice([("pipelines", 28), ("textures", 19), ("pipelines", 33), ("files", 41)])
            out.append("slow: frame %d %.1f ms: game 9.8, replay 8.1, %s %.1f, gpu 12.6" % (frame, 17 + ms, what, ms))
    if sink > 10:
        out.insert(300, "mem: emergency, 371 MiB free, textures let go")
    open(os.path.join(HERE, name), "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")


log("before.log", 1, 6.2, 1.4, 10.2, "version 0.8.0 (made-up example), driver 25.1-7, translator 2ad5..27, changed: none", 22)
log("after.log", 2, 4.5, 1.1, 9.4, "version 0.9.0 (made-up example), driver 25.1-7, translator 2ad5..27, changed: NEAR_SAME=1", 0)
r = random.Random(5)
with open(os.path.join(HERE, "frames.csv"), "w", newline="", encoding="utf-8") as f:
    w = csv.writer(f, lineterminator="\n")
    w.writerow(["frame", "ms", "game", "replay", "gpu", "draws", "reason"])
    for i in range(3000):
        ms, why = 16.68 + r.gauss(0, .35), ""
        if r.random() < .004:
            ms, why = r.choice([(33.4, "pipeline"), (33.3, "textures"), (50.1, "file"), (41.0, "pipeline")])
        w.writerow([i, "%.2f" % ms, "%.1f" % r.gauss(9, 1), "%.1f" % r.gauss(8.2, 1), "%.1f" % r.gauss(12, 1), int(r.gauss(1600, 200)), why])
