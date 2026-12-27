// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

int main() {
    sl_test::processor_tests();
    sl_test::band_tests();
    if (sl_test::g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", sl_test::g_failed);
        return 1;
    }
    std::printf("dsp_stereo_lock: all checks passed\n");
    return 0;
}
