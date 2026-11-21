// SPDX-License-Identifier: GPL-3.0-or-later
//
// Modulation descriptor (ADR-0339, plan §7 T1): a swept delayed copy on
// noise reads back its delay, depth and rate; a static copy is a double, not
// a chorus; plain noise has no copy; a leaking stem is refused. A fast sweep
// is documented as not found (the 85 ms block smears it), not asserted as
// found: the descriptor is blind and says so.
#include <cmath>
#include <cstdio>

#include "refx_descriptors.h"
#include "refx_synth.h"

using namespace sonora::analyze;
using namespace refx_synth;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

RefxEffect describe(const std::vector<double>& y, double leak_db = -40.0) {
    const std::size_t n = y.size();
    RefxModulationDescriptor d;
    RefxEffect e;
    std::string error;
    check(d.describe(stem(to_float(y, n, 0.3), to_float(y, n, 0.3), leak_db), 0.0, e, error), "describe runs");
    return e;
}

std::vector<double> source() {
    const std::size_t n = 10 * 48000;
    auto x = noise(n + 4096, 3);
    x.resize(n);
    return x;
}

void test_chorus() {
    const auto e = describe(chorus(source(), 0.7, 15.0, 3.0, 0.8));
    check(e.grade == RefxGrade::Approximate && e.method == RefxMethod::Dsp, "chorus: Approximate, Dsp");
    check(std::fabs(param(e, "delay_ms") - 15.0) <= 1.5, "delay 15 ms +-1.5");
    check(std::fabs(param(e, "depth_ms") - 3.0) <= 0.75, "depth 3 ms +-25 %");
    check(std::fabs(param(e, "rate_hz") - 0.8) <= 0.16, "rate 0.8 Hz +-20 %");
    check(param(e, "periodicity") >= 0.4, "the sweep is periodic");
}

void test_double_and_nothing() {
    auto e = describe(chorus(source(), 0.7, 20.0, 0.0, 0.8));
    check(e.grade == RefxGrade::Approximate && std::fabs(param(e, "delay_ms") - 20.0) <= 0.5,
          "static copy: delay 20 ms +-0.5");
    check(param(e, "rate_hz") == 0.0 && param(e, "depth_ms") < 0.5, "static copy: no sweep");
    check(e.reason.find("without a periodic sweep") != std::string::npos, "static copy: not called a chorus");
    e = describe(source());
    check(e.grade == RefxGrade::NotReached && e.params.empty() && !e.reason.empty(),
          "plain noise: not reached, with a reason");
}

void test_leak_and_determinism() {
    const auto y = chorus(source(), 0.7, 15.0, 3.0, 0.8);
    auto e = describe(y, -8.0);
    check(e.grade == RefxGrade::NotReached && e.reason.find("leaks") != std::string::npos,
          "leak worse than -6 dB: not reached");
    const auto a = describe(y), b = describe(y);
    bool same = a.params.size() == b.params.size();
    for (std::size_t i = 0; same && i < a.params.size(); ++i) same = a.params[i].value == b.params[i].value;
    check(same, "same input, same numbers");
    check(a.grade != RefxGrade::Matched && a.grade != RefxGrade::Exact, "never Matched or Exact blind");
}

}  // namespace

int main() {
    test_chorus();
    test_double_and_nothing();
    test_leak_and_determinism();
    if (g_failures) return 1;
    std::puts("refx modulation: ok");
    return 0;
}
