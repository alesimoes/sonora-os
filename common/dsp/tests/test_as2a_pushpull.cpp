// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A's operating points and its push-pull output: V1 about 0.45 mA,
// the concertina 0.09 mA, the output pair about 15 mA each (the owner's
// ngspice study: 0.454 mA, 0.0903 mA, 14.85 mA, plates at 217 V, 4.9 V on
// the cathodes), the transformer's reflected 17.07k, the pair's balance under
// antiphase drive, and a secondary free of DC (ADR-0356, "Measurement bars").
#include <cmath>
#include <cstdio>
#include <vector>

#include "as2a_util.h"
#include "check.h"
#include "sonora/dsp/as2a_output.h"
#include "sonora/dsp/as2a_stage.h"
#include "sonora/dsp/as2a_tubes.h"

namespace {

using namespace as2a_test;
using sonora::dsp::As2aAudioPath;

int test_operating_points() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    const auto op = p.operating_point();
    std::printf("V1 %.4f mA, V2 %.4f mA, V3 %.3f mA at %.1f V, reflected %.0f ohm\n", op.v1_ip * 1e3,
                op.v2_ip * 1e3, op.v3_ip * 1e3, op.v3_plate_volts, op.reflected_load_ohms);
    CHECK(std::fabs(op.v1_ip / 0.454e-3 - 1.0) < 0.2);
    CHECK(std::fabs(op.v2_ip / 0.09e-3 - 1.0) < 0.3);
    CHECK(std::fabs(op.v3_ip / 14.85e-3 - 1.0) < 0.2);
    CHECK(std::fabs(op.v3_plate_volts - 217.0) < 6.0);
    CHECK(std::fabs(op.reflected_load_ohms / 17067.0 - 1.0) < 0.01);
    return 0;
}

// The pair alone, driven in antiphase from the concertina's operating point,
// at 192 kHz with the law evaluated directly.
int test_push_pull_balance() {
    using namespace sonora::dsp;
    as2a::TubeEval ax7, out;
    ax7.dev = as2a::device_12ax7();
    out.dev = as2a::device_output_standin();
    const double dt = 1.0 / 192000.0;
    as2a::Preamp pre;
    as2a::PushPull pp;
    CHECK(pre.prepare(dt, &ax7));
    CHECK(pp.prepare(dt, &out, pre));
    const int period = 100, periods = 120, measure = 20;
    double sum_a = 0.0, sum_b = 0.0, sum_v = 0.0, s1 = 0.0, c1 = 0.0, s2 = 0.0, c2 = 0.0;
    for (int i = 0; i < period * periods; ++i) {
        const double s = 3.0 * std::sin(2.0 * as2a_test::kPi * i / period);
        const double v = pp.tick(pre.v2_plate_volts() - s, pre.v2_cathode_volts() + s);
        if (i >= period * (periods - measure)) {
            sum_a += pp.last_ip_a();
            sum_b += pp.last_ip_b();
            sum_v += v;
            s1 += v * std::sin(2.0 * as2a_test::kPi * i / period);
            c1 += v * std::cos(2.0 * as2a_test::kPi * i / period);
            s2 += v * std::sin(4.0 * as2a_test::kPi * i / period);
            c2 += v * std::cos(4.0 * as2a_test::kPi * i / period);
        }
    }
    const double n = period * measure;
    const double h1 = std::hypot(s1, c1) * 2.0 / n, h2 = std::hypot(s2, c2) * 2.0 / n;
    std::printf("push-pull: mean ipA - ipB %.3e A, mean secondary %.3e V, fundamental %.2f V, H2 %.4f %%\n",
                (sum_a - sum_b) / n, sum_v / n, h1, 100.0 * h2 / h1);
    CHECK(h1 > 1.0);
    // Mirrored drive, identical tubes: the two means agree to a thousandth of
    // the bias. A fixed ampere bar is the wrong yardstick: the Jiles-Atherton
    // core's hysteresis is not odd-symmetric over a finite window of a hard
    // drive, and the plate currents carry its few-microampere residue (4e-6 A
    // on 14.85 mA, 0.03 %), which no tube mismatch is behind.
    const double mean_ip = 0.5 * (sum_a + sum_b) / n;
    CHECK(mean_ip > 0.0);
    CHECK(std::fabs(sum_a - sum_b) / n < 1e-3 * mean_ip);
    CHECK(std::fabs(sum_v / n) < 1e-3 * h1);
    CHECK(h2 / h1 < 0.02);  // the even order cancels in the differential output
    CHECK(pp.restarts() == 0);
    return 0;
}

int test_secondary_is_dc_free_when_driven_hard() {
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        const int period = 48, settle = 24000, measure = 20 * period;
        const Run r = run_tone(p, 1.0 / period, 6.0, settle + measure);
        double sum = 0.0, peak = 0.0;
        for (int i = settle; i < settle + measure; ++i) {
            sum += r.out[static_cast<std::size_t>(i)];
            peak = std::fmax(peak, std::fabs(r.out[static_cast<std::size_t>(i)]));
        }
        std::printf("DC at +6 dBFS, %ux: mean %.3e, peak %.3f\n", f, sum / measure, peak);
        CHECK(peak > 1.0);
        CHECK(std::fabs(sum / measure) < 0.01 * peak);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_operating_points();
    failed += test_push_pull_balance();
    failed += test_secondary_is_dc_free_when_driven_hard();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a pushpull: all passed\n");
    return 0;
}
