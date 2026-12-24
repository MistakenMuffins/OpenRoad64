// The little that every test needs: say what was checked, and count what went wrong.
#pragma once

#include <cstdio>

inline int g_failures = 0;

inline void expect(bool is_right, const char* what) {
    std::printf("%-5s %s\n", is_right ? "ok" : "WRONG", what);
    g_failures += is_right ? 0 : 1;
}

inline int finishTest(const char* name) {
    std::printf("%s: %d failed\n", name, g_failures);
    return g_failures == 0 ? 0 : 1;
}
