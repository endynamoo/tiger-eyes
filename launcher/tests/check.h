// SPDX-License-Identifier: GPL-2.0-or-later
// The self-tests' one tool: a line for each thing, "ok" or "FAIL", and the number of failures at the end.
#pragma once

#include <cstdio>
#include <string>

inline int g_failures = 0;
inline void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
inline void Is(const std::string& got, const std::string& want, const char* what) {
    Check(got == want, what);
    if (got != want) std::printf("      got:  %s\n      want: %s\n", got.c_str(), want.c_str());
}
inline int Done() {
    std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
