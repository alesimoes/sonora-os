// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reverb descriptor (ADR-0339, plan §7 T1/T2): noise bursts through tails of
// known RT60 must read back within 10 % per band; a dry or continuous stem
// has no decay to read; a leaking stem is refused or capped, never graded
// above Approximate; the same input gives the same numbers.
#include <cmath>
#include <cstdio>

#include "refx_descriptors.h"
#include "refx_signal.h"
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

bool within(double v, double truth, double frac) { return std::fabs(v - truth) <= frac * truth; }

RefxEffect describe(const RefxStemAudio& s) {
    RefxReverbDescriptor d;
    RefxEffect e;
    std::string error;
    check(d.describe(s, 0.0, e, error), "describe runs");
    return e;
}

RefxStemAudio wet_stem(const std::vector<double>& tail_ir, double leak_db = -40.0) {
    const auto x = bursts(24.0, 0.15, 3.0, 1);
    const auto y = convolve(x, tail_ir);
    const std::size_t n = x.size();
    return stem(to_float(y, n, 0.2), to_float(y, n, 0.2), leak_db);
}

void test_rt60() {
    for (double rt : {0.5, 1.0, 2.0}) {
        const auto e = describe(wet_stem(tail(rt, 7)));
        check(e.grade == RefxGrade::Approximate && e.method == RefxMethod::Dsp, "wet stem: Approximate, Dsp");
        check(within(param(e, "decay_s_1k"), rt, 0.10), "RT60 at 1 kHz within 10 %");
        check(within(param(e, "decay_s_500"), rt, 0.10) && within(param(e, "decay_s_2k"), rt, 0.10),
              "RT60 in the neighbouring octaves within 10 %");
        check(param(e, "decays_1k") >= 3.0, "at least 3 decays back the value");
    }
}

void test_frequency_dependent() {
    const auto lows = refx::band(tail(2.0, 8), kRate, 0.0, 600.0);
    const auto highs = refx::band(tail(0.5, 9), kRate, 1200.0, 0.0);
    std::vector<double> ir(lows.size() > highs.size() ? lows.size() : highs.size(), 0.0);
    for (std::size_t i = 0; i < lows.size(); ++i) ir[i] += lows[i];
    for (std::size_t i = 0; i < highs.size(); ++i) ir[i] += highs[i];
    const auto e = describe(wet_stem(ir));
    check(within(param(e, "decay_s_500"), 2.0, 0.15), "long low tail read at 500 Hz");
    check(within(param(e, "decay_s_4k"), 0.5, 0.15), "short high tail read at 4 kHz");
}

void test_nothing_to_read() {
    const auto x = bursts(24.0, 0.15, 3.0, 1);
    const std::size_t n = x.size();
    // Dry bursts end in one frame: the fall is too fast for a T20 fit.
    auto e = describe(stem(to_float(x, n), to_float(x, n)));
    check(e.grade == RefxGrade::NotReached && !e.reason.empty() && e.params.empty(), "dry: not reached, reason");
    const auto c = noise(n, 5);
    e = describe(stem(to_float(c, n, 0.3), to_float(c, n, 0.3)));
    check(e.grade == RefxGrade::NotReached, "continuous noise has no gap: not reached");
}

void test_leak_caps_and_determinism() {
    const auto ir = tail(1.0, 7);
    auto e = describe(wet_stem(ir, -4.0));
    check(e.grade == RefxGrade::NotReached && e.reason.find("leaks") != std::string::npos,
          "leak -4 dB (worse than -6): not reached for a time-based effect");
    e = describe(wet_stem(ir, -15.0));
    check(e.grade == RefxGrade::Approximate, "leak at -15 dB: still Approximate");
    for (double leak : {-40.0, -15.0, -8.0, -3.0}) {
        e = describe(wet_stem(ir, leak));
        check(e.grade != RefxGrade::Matched && e.grade != RefxGrade::Exact, "never Matched or Exact blind");
    }
    const auto a = describe(wet_stem(ir)), b = describe(wet_stem(ir));
    bool same = a.params.size() == b.params.size();
    for (std::size_t i = 0; same && i < a.params.size(); ++i) same = a.params[i].value == b.params[i].value;
    check(same, "same input, same numbers");
}

}  // namespace

int main() {
    test_rt60();
    test_frequency_dependent();
    test_nothing_to_read();
    test_leak_caps_and_determinism();
    if (g_failures) return 1;
    std::puts("refx reverb: ok");
    return 0;
}
