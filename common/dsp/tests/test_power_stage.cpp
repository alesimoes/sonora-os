// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice A2 of planning/plans/native-classic-heads.md writes this test. It
// fails until then: an unwritten check is not a passing one.
#include <cstdio>

int main() {
    std::fputs("power_stage: not written yet\n", stderr);
    return 1;
}
