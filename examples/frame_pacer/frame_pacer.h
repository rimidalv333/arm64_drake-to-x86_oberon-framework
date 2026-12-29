// SPDX-License-Identifier: Apache-2.0
// A frame cap that never runs ahead of the screen (docs/06-replay.md 6.8, tools/analysis/pace_sim.py).
//
// A screen called "60 Hz" shows 59.94 pictures a second. A title capped at 60.00 makes a thousandth more: the queue to the screen fills within a minute, and from then on every picture is shown two or
// three refreshes late. So: the cap is the screen's real rate (or an exact part of it), a frame begins only while there is room in the queue, and after a slow frame the
// beat starts anew, no catching up.
// The waiting: sleep until about 1.5 ms before the time, then look at the clock. The time stamp counter is the clock: clock_gettime is a system call on the console, 0.8 us.
// Clock and Sleep are given in, so that a test can run an hour in a millisecond.
#pragma once
#include <cstdint>

template <class Clock, class Sleep> class FramePacer {   // Clock: () -> ns; Sleep: (ns)
public:
    FramePacer(Clock c, Sleep s, double hz, int each = 1) : now(c), sleep(s), step((int64_t)(1e9 * each / hz)) {}
    void rate(double hz, int each) { step = (int64_t)(1e9 * each / hz); due = 0; }
    // before a frame begins. `queued`: pictures made and not on the screen yet; `ahead`: how many of them may be (1 is enough)
    template <class WaitForOne> void begin_frame(int queued, int ahead, WaitForOne wait_for_one) {
        while (queued > ahead) wait_for_one(), queued--;
        int64_t t = now();
        if (due && t < due) {
            if (due - t > kSpin) sleep(due - t - kSpin);
            while ((t = now()) < due) {}
        }
        due = !due || t - due > step ? t + step : due + step;    // (late by more than a frame: the beat begins here)
    }
private:
    static constexpr int64_t kSpin = 1500000;
    Clock now;
    Sleep sleep;
    int64_t step, due = 0;
};
