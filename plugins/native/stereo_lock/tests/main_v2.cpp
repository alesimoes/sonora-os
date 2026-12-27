// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

int main() {
    sl_test::law_tests();
    sl_test::compress_tests();
    sl_test::monitor_tests();
    if (sl_test::g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", sl_test::g_failed);
        return 1;
    }
    std::printf("dsp_stereo_lock_v2: all checks passed\n");
    return 0;
}
