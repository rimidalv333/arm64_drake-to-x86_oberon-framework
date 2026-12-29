// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 -O2 self_check_test.cpp && ./a.out
#include <cstdio>
#include "self_checking_shortcut.h"
static void tell(uint64_t kind, uint64_t uses, int strikes) { std::printf("the short way was wrong for program %llu after %llu uses (%d)\n", (unsigned long long)kind, (unsigned long long)uses, strikes); }
int main() {
    SelfCheck right({}, tell), wrong({}, tell);
    for (uint64_t i = 0; i < 20000000; i++) if (right.allowed() && right.check(i % 700)) right.compare(i % 700, true);
    std::printf("right: %llu uses, %llu looked at (%.3f %%), still on: %d\n", (unsigned long long)right.uses, (unsigned long long)right.checks, 100. * right.checks / right.uses, right.allowed());
    uint64_t shown = 0;                          // (wrong for one program out of 700, which turns up late)
    for (uint64_t i = 0; i < 20000000 && wrong.allowed(); i++) {
        const uint64_t kind = i > 1000000 && i % 700 == 3 ? 9999 : i % 700;
        if (wrong.check(kind)) wrong.compare(kind, kind != 9999);
        else shown += kind == 9999;
    }
    std::printf("wrong for one: off after %llu uses, %llu wrong pictures shown\n", (unsigned long long)wrong.uses, (unsigned long long)shown);
    return !(right.allowed() && !wrong.allowed() && !shown);
}
