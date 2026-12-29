// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 settings_test.cpp && ./a.out
#include <cstdio>
#include <cstring>
#include "settings_file.h"
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
int main() {
    Settings s;
    s.parse("\xef\xbb\xbf# a remark\r\nSCALE = 80   # percent\r\nCOLOR=#ff0000\r\nEMPTY=\r\nPATH=a b#c\r\nON=1\nOFF=0 # off\nSCALE=90\n=5\nnothing here\nTYPPO=1\nBIG=99999\nWORD=abc\nLAST=7");
    CHECK(!std::strcmp(s.get("SCALE"), "90") && !std::strcmp(s.get("COLOR"), "#ff0000") && !std::strcmp(s.get("EMPTY"), "") && !std::strcmp(s.get("PATH"), "a b#c"));
    CHECK(s.on("ON", false) && !s.on("OFF", true) && s.on("NOT_THERE", true) && s.on("EMPTY", true) && !s.on("EMPTY", false));
    CHECK(s.number("BIG", 5, 0, 100) == 100 && s.number("WORD", 5, 0, 100) == 5 && s.number("LAST", 5, 0, 100) == 7 && s.number("NOT_THERE", 5, 0, 100) == 5);
    const auto u = s.unknown();
    CHECK(u.size() == 1 && u[0] == "TYPPO");
    std::puts(bad ? "settings: FAILED" : "settings: ok");
    return bad != 0;
}
