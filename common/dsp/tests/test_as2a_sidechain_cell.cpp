// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cell's published behaviour, held through the whole AS-2A side chain
// and the stand-in divider, not on the cell alone (test_opto.cpp and the
// opto processor's suite hold the cell): release about 0.06 s for half,
// 0.5 to 5 s complete, longer after longer and deeper reduction, a very
// fast attack. The release is read as the dB of reduction left, the way
// the reissue's manual states it. The bars were set from a Python port of
// the same equations (50 % in 51 to 78 ms; complete in 0.27 s after 50 ms
// of reduction and 3.9 s after 2 s).
#include <cmath>
#include <cstdio>

#include "as2a_sidechain_rig.h"
#include "check.h"
#include "sonora/dsp/math.h"

namespace {

using as2a_rig::peak_volts;
using as2a_rig::Rig;

struct Release {
    double depth_db = 0.0, t50 = -1.0, t_complete = -1.0;
};

// A tone at 0 dBu for `burst` seconds, then silence; the times the
// reduction takes to halve and to fall under 0.5 dB.
Release release_after(double fs, double burst_s, double dbu, double max_s) {
    Rig r(fs, 1.0, false, true);
    Release out;
    out.depth_db = r.tone(1000.0, peak_volts(dbu), burst_s, 0.01);
    // The two thresholds in one pass over silence.
    const long n = static_cast<long>(max_s * fs);
    for (long i = 0; i < n; ++i) {
        const double g = r.step(0.0);
        const double t = static_cast<double>(i + 1) / fs;
        if (out.t50 < 0.0 && g <= 0.5 * out.depth_db) out.t50 = t;
        if (out.t_complete < 0.0 && g <= 0.5) { out.t_complete = t; break; }
    }
    return out;
}

int test_release_published() {
    const Release l = release_after(48000.0, 2.0, 0.0, 8.0);
    std::printf("  after 2 s at 0 dBu (%.1f dB): half in %.0f ms, complete in %.2f s\n", l.depth_db,
                1000.0 * l.t50, l.t_complete);
    CHECK(l.depth_db > 14.0);
    CHECK(l.t50 > 0.040 && l.t50 < 0.080);        // about 0.06 s for 50 %
    CHECK(l.t_complete > 0.5 && l.t_complete < 5.0);  // 0.5 to 5 s complete
    return 0;
}

// Program dependence: the same tone for longer leaves a longer release.
int test_program_dependence() {
    const Release s = release_after(48000.0, 0.05, 0.0, 8.0);
    const Release m = release_after(48000.0, 0.3, 0.0, 8.0);
    const Release l = release_after(48000.0, 2.0, 0.0, 8.0);
    std::printf("  complete release: %.2f s after 50 ms, %.2f s after 0.3 s, %.2f s after 2 s\n",
                s.t_complete, m.t_complete, l.t_complete);
    CHECK(s.t_complete > 0.0 && m.t_complete > s.t_complete + 0.2 && l.t_complete > m.t_complete + 0.2);
    CHECK(l.t_complete > 5.0 * s.t_complete);
    CHECK(l.t50 > s.t50);
    // Deeper reduction releases longer too, at the same length of burst.
    const Release shallow = release_after(48000.0, 1.0, -20.0, 8.0);
    const Release deep = release_after(48000.0, 1.0, 0.0, 8.0);
    std::printf("  1 s at -20 dBu (%.1f dB): complete %.2f s; at 0 dBu (%.1f dB): %.2f s\n",
                shallow.depth_db, shallow.t_complete, deep.depth_db, deep.t_complete);
    CHECK(deep.t_complete > shallow.t_complete);
    return 0;
}

// The release does not depend on the rate the side chain runs at.
int test_rates() {
    double t50[3];
    int k = 0;
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const Release r = release_after(fs, 0.3, 0.0, 3.0);
        t50[k++] = r.t50;
        std::printf("  %.0f Hz: depth %.1f dB, half in %.1f ms\n", fs, r.depth_db, 1000.0 * r.t50);
        CHECK(r.t50 > 0.040 && r.t50 < 0.080);
    }
    CHECK(std::fabs(t50[0] / t50[1] - 1.0) < 0.06);
    CHECK(std::fabs(t50[2] / t50[1] - 1.0) < 0.06);
    return 0;
}

// Attack: 10 dB of reduction within 10 ms at +10 dBu, far faster than the
// release's half time.
int test_attack() {
    Rig r(48000.0, 1.0, false, true);
    const double t10 = r.seconds_to_db(10.0, peak_volts(10.0), 1000.0, 0.5);
    std::printf("  attack to 10 dB at +10 dBu: %.2f ms\n", 1000.0 * t10);
    CHECK(t10 > 0.0 && t10 < 0.010);
    const Release l = release_after(48000.0, 2.0, 0.0, 8.0);
    CHECK(t10 < 0.2 * l.t50);
    return 0;
}

// Feedback: the tap is the divider's output, so the reduction settles
// rather than running away; a second burst after the release restarts it.
int test_settles() {
    Rig r(48000.0, 1.0, false, true);
    const double a = r.tone(1000.0, peak_volts(0.0), 2.0, 0.2);
    const double b = r.tone(1000.0, peak_volts(0.0), 1.0, 0.2);
    std::printf("  reduction at 2 s %.2f dB, at 3 s %.2f dB\n", a, b);
    CHECK(std::fabs(b - a) < 1.0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_release_published();
    failed += test_program_dependence();
    failed += test_rates();
    failed += test_attack();
    failed += test_settles();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a_sidechain_cell: all passed\n");
    return 0;
}
