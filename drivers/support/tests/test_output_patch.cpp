// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>

#include "sonora/output_patch.h"

#define CHECK(c)                                                          \
    do {                                                                  \
        if (!(c)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                     \
        }                                                                 \
    } while (0)

int main() {
    using sonora::drivers::patched_outputs;
    CHECK(patched_outputs(2, 2, true) == 2);
    // A program listens beside the device, or to one output more.
    CHECK(patched_outputs(2, 4, true) == 2);
    // The device is gone, or there never was one: only the program is left.
    CHECK(patched_outputs(0, 2, false) == 0);
    // Taken off a device that is still there: a patch made by hand stands.
    CHECK(patched_outputs(0, 2, true) == 2);
    CHECK(patched_outputs(0, 0, true) == 0);
    std::printf("test_output_patch: ok\n");
    return 0;
}
