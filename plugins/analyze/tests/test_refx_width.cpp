// SPDX-License-Identifier: GPL-3.0-or-later
//
// Width descriptor (ADR-0339, plan §7 T1/T2) on synthetic stems of known
// image: independent noise, a half-gain copy, a delayed copy, a low-band
// mono with wide highs, a silent stem, and a leaking one.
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

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

RefxEffect describe(const RefxStemAudio& s) {
    RefxWidthDescriptor d;
    RefxEffect e;
    std::string error;
    check(d.describe(s, 0.0, e, error), "describe runs");
    return e;
}

void test_known_images() {
    const std::size_t n = 5 * 48000;
    const auto a = noise(n, 1), b = noise(n, 2);
    auto e = describe(stem(to_float(a, n), to_float(b, n)));
    check(e.grade == RefxGrade::Approximate && e.method == RefxMethod::Dsp, "independent: measured, Approximate");
    check(near(param(e, "correlation"), 0.0, 0.05), "independent: correlation 0 +-0.05");
    check(near(param(e, "side_mid_db"), 0.0, 1.5), "independent: side = mid +-1.5 dB");

    e = describe(stem(to_float(a, n), to_float(a, n, 0.5)));
    check(near(param(e, "correlation"), 1.0, 0.05), "half-gain copy: correlation 1");
    // M = 0.75 a, S = 0.25 a: -9.54 dB.
    check(near(param(e, "side_mid_db"), -9.54, 1.5), "half-gain copy: side/mid -9.5 dB +-1.5");
    check(near(param(e, "side_mid_db_low"), -9.54, 1.5) && near(param(e, "side_mid_db_high"), -9.54, 1.5),
          "half-gain copy: the same in every region");

    std::vector<double> delayed(n, 0.0);
    for (std::size_t i = 576; i < n; ++i) delayed[i] = a[i - 576];  // 12 ms
    e = describe(stem(to_float(a, n), to_float(delayed, n)));
    check(near(param(e, "haas_lag_ms"), 12.0, 0.5), "Haas lag 12 ms +-0.5");
    check(param(e, "haas_peak") > 0.9, "Haas peak is strong");
}

void test_regions() {
    const std::size_t n = 5 * 48000;
    const auto common = noise(n, 3);
    const auto low = refx::band(common, kRate, 0.0, 200.0);
    const auto hi_l = refx::band(noise(n, 4), kRate, 6000.0, 0.0);
    const auto hi_r = refx::band(noise(n, 5), kRate, 6000.0, 0.0);
    std::vector<double> l(n), r(n);
    for (std::size_t i = 0; i < n; ++i) {
        l[i] = low[i] + hi_l[i];
        r[i] = low[i] + hi_r[i];
    }
    const auto e = describe(stem(to_float(l, n), to_float(r, n)));
    check(param(e, "side_mid_db_low") < -15.0, "mono lows: side far under mid");
    check(near(param(e, "side_mid_db_high"), 0.0, 1.5), "independent highs: side = mid +-1.5");
}

void test_refusals_and_caps() {
    const std::size_t n = 48000;
    auto e = describe(stem(to_float({}, n), to_float(noise(n, 1), n)));
    check(e.grade == RefxGrade::NotReached && !e.reason.empty(), "one-sided stem is not reached, with a reason");
    const auto a = noise(n, 1), b = noise(n, 2);
    e = describe(stem(to_float(a, n), to_float(b, n), -8.0));
    check(e.grade == RefxGrade::Approximate && e.reason.find("leaks") != std::string::npos,
          "a leaking stem says so and is never above Approximate");
    for (double leak : {-40.0, -8.0, -3.0}) {
        e = describe(stem(to_float(a, n), to_float(b, n), leak));
        check(e.grade != RefxGrade::Matched && e.grade != RefxGrade::Exact, "never Matched or Exact blind");
    }
    RefxWidthDescriptor d;
    RefxEffect out;
    std::string error;
    check(!d.describe(stem(to_float(a, n), to_float(b, n - 1)), 0.0, out, error) && !error.empty(),
          "mismatched channel lengths are an error");
}

}  // namespace

int main() {
    test_known_images();
    test_regions();
    test_refusals_and_caps();
    if (g_failures) return 1;
    std::puts("refx width: ok");
    return 0;
}
