// SPDX-License-Identifier: GPL-3.0-or-later
//
// Report (cases.h). In the suite's library because the cases are: a program
// that links them without check.cpp has to find it.
#include <cstdio>

#include "cases.h"

namespace sonora::native::suites::amp_heads {

void Report::check(const std::string& what, double value, double bar) {
    ++checks;
    if (value <= bar) return;  // NaN fails
    ++failures;
    std::printf("FAIL %s: %.6g, bar %.6g\n", what.c_str(), value, bar);
}

void Report::fail(const std::string& what) {
    ++checks;
    ++failures;
    std::printf("FAIL %s\n", what.c_str());
}

}  // namespace sonora::native::suites::amp_heads
