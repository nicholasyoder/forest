// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cstdio>
#include <cstdlib>

namespace foresttest {

inline int g_failures = 0;

inline void expect(bool cond, const char *what, const char *file, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL (%s:%d): %s\n", file, line, what);
        ++g_failures;
    }
}

inline int finish(const char *suite) {
    if (g_failures != 0) {
        std::fprintf(stderr, "%s: %d failure(s)\n", suite, g_failures);
        return EXIT_FAILURE;
    }
    std::printf("%s: all passed\n", suite);
    return EXIT_SUCCESS;
}

} // namespace foresttest

#define EXPECT(cond, msg) ::foresttest::expect((cond), (msg), __FILE__, __LINE__)
