// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 -O2 frame_pacer_test.cpp && ./a.out
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>
#include "frame_pacer.h"
int main() {
    int bad = 0;
    for (const double cap : {60.0, 60000.0 / 1001.0}) {
        for (const int ahead : {2, 1}) {
            int64_t t = 1;                                    // (made-up time)
            std::mt19937 r(1);
            FramePacer pacer([&] { return t += 40; }, [&](int64_t ns) { t += ns + (int64_t)(r() % 300000); }, cap);
            const double refresh = 1e9 * 1001 / 60000;
            std::deque<int64_t> queue;                        // (when each picture gets to the screen)
            int64_t last = 0;
            double delay = 0;
            long twice = 0, n = 0;
            for (long i = 0; i < 60 * 60 * 20; i++) {         // (20 minutes)
                while (!queue.empty() && queue.front() <= t) queue.pop_front();
                pacer.begin_frame((int)queue.size(), ahead, [&] { t = std::max(t, queue.front()), queue.pop_front(); });
                const int64_t begin = t;
                t += 9000000 + (int64_t)(r() % 4000000) + (r() % 500 == 0 ? 12000000 : 0);
                int64_t shown = (int64_t)(std::ceil((double)t / refresh) * refresh);
                if (shown < last + (int64_t)(refresh * .5)) shown = last + (int64_t)refresh;
                if (last && shown - last > (int64_t)(refresh * 1.5)) twice++;
                last = shown, queue.push_back(shown);
                if (i > 60 * 60 * 10) delay += (double)(shown - begin), n++;
            }
            std::printf("cap %.2f, %d may wait: a picture reaches the screen %.1f ms after its frame began; %ld stayed twice\n", cap, ahead, delay / (double)n / 1e6, twice);
            if (ahead == 1 && delay / (double)n > 36e6) bad = 1;
        }
    }
    return bad;
}
