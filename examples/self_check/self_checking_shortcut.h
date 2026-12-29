// SPDX-License-Identifier: Apache-2.0
// A risky shortcut that proves itself while people play (docs/09-native-60.md 9.5).
//
// "This draw is nearly the last one: bind only what differs." It is five to ten times faster, and nobody can prove it right for every draw of a title. So the long way runs beside
// it now and then, and both are compared: often at the start, for every kind (program) at its first uses, then ever more rarely. A difference is a line in the log. At the third the
// shortcut is off for the rest of the run. The player sees nothing, the log tells which program to look at.
//
//   if (shortcut.allowed()) {
//       const bool check = shortcut.check(program);
//       Result quick = short_way(draw);
//       if (check) { Result whole = long_way(draw); if (shortcut.compare(program, quick == whole)) use(quick); else use(whole); }
//       else use(quick);
//   }
// One thread calls it: the one that replays. Compare results (what would be bound), do not draw twice.
#pragma once
#include <cstdint>
#include <unordered_map>

struct SelfCheckPace { uint32_t first = 2000, each_kind = 16, often = 64, later = 256, rarely = 1024; uint64_t soon = 200000, long_run = 5000000; int strikes = 3; };

class SelfCheck {
public:
    explicit SelfCheck(SelfCheckPace p = {}, void (*tell)(uint64_t kind, uint64_t uses, int strikes) = nullptr) : pace(p), report(tell) {}
    bool allowed() const { return wrong < pace.strikes; }
    bool check(uint64_t kind) {
        const uint64_t n = uses++;
        uint32_t& k = kinds[kind];
        if (k < pace.each_kind) { k++; return true; }
        if (n < pace.first) return true;
        return n % (n < pace.soon ? pace.often : n < pace.long_run ? pace.later : pace.rarely) == 0;   // (a prime step would do as well: no pattern of the draws lines up for long)
    }
    bool compare(uint64_t kind, bool same) {     // (returns `same`)
        checks++;
        if (!same) {
            wrong++;
            if (report) report(kind, uses, wrong);
        }
        return same;
    }
    uint64_t uses = 0, checks = 0;               // (for the log: "N short, M looked at, K wrong")
    int wrong = 0;
private:
    SelfCheckPace pace;
    void (*report)(uint64_t, uint64_t, int);
    std::unordered_map<uint64_t, uint32_t> kinds;
};
