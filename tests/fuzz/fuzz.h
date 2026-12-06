// SPDX-License-Identifier: LGPL-3.0-or-later
//
// Shared entry point and invariant check for Forest's fuzz targets.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#define FOREST_FUZZ_CHECK(cond)                                                \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FUZZ INVARIANT FAILED: %s (%s:%d)\n", #cond,      \
                __FILE__, __LINE__);                                           \
            __builtin_trap();                                                  \
        }                                                                      \
    } while (0)
