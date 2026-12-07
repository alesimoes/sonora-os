// SPDX-License-Identifier: GPL-3.0-or-later
//
// ValveStage levels and costs (valve_stage.h, ADR-0357): makeup with auto
// level on and off, the reference level, bias on the triode circuit (the
// review's B1), supply sag, the pentode solver's iteration bound, and
// process() before prepare(). A stub makeup_for() or sag() fails here.
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "sonora/dsp/valve_stage.h"
#include "valve_test_util.h"

namespace {

using sonora::dsp::ValveKind;
using sonora::dsp::ValveSolver;
using sonora::dsp::ValveStage;
using sonora::dsp::ValveStageConfig;

constexpr double kFs = 48000.0;

ValveStageConfig config(ValveKind k, ValveSolver s, bool sag = false) {
    ValveStageConfig c;
    c.kind = k;
    c.solver = s;
    c.supply_sag = sag;
    return c;
}

const char* name(ValveKind k, ValveSolver s) {
    if (k == ValveKind::Triode) return s == ValveSolver::Circuit ? "triode circuit" : "triode curve";
    return s == ValveSolver::Circuit ? "pentode circuit" : "pentode curve";
}

std::vector<float> run(ValveStage& st, std::vector<float> x) {
    for (std::size_t i = 0; i < x.size(); i += 512) {
        const std::size_t n = x.size() - i < 512 ? x.size() - i : 512;
        st.process(x.data() + i, static_cast<std::uint32_t>(n));
    }
    return x;
}

// RMS of y over its last `len` samples (whole cycles of the test tones).
double rms(const std::vector<float>& y, std::size_t len) {
    double s = 0.0;
    for (std::size_t i = y.size() - len; i < y.size(); ++i) s += static_cast<double>(y[i]) * y[i];
    return std::sqrt(s / static_cast<double>(len));
}

// Output re input, dB, for a 1 kHz sine of peak `amp` after 1 s.
double gain_db(ValveStage& st, double amp) {
    st.reset();
    const std::vector<float> y = run(st, valve_test::sine(1000.0, amp, kFs, 48000));
    return valve_test::db(rms(y, 24000) / (amp / std::sqrt(2.0)));
}

double dbfs(double db) { return std::pow(10.0, db / 20.0); }

// Auto level off: the clean level is unity at any drive.
int test_clean_unity_without_auto_level() {
    for (ValveKind k : {ValveKind::Pentode, ValveKind::Triode}) {
        for (ValveSolver s : {ValveSolver::Circuit, ValveSolver::Curve}) {
            ValveStage st(config(k, s));
            CHECK(st.prepare(kFs, 512, 2));
            st.set_auto_level(false);
            for (double drive : {0.0, 12.0}) {
                st.set_drive_db(drive);
                const double g = gain_db(st, dbfs(-40.0));
                std::printf("%s, auto off, drive %+.0f: clean gain %.3f dB\n", name(k, s), drive, g);
                CHECK_LE(std::fabs(g), 0.1, "clean gain, auto level off (dB)");
            }
        }
    }
    return 0;
}

// Auto level on: the reference sine (-18 dBFS) comes back within 1 dB
// over drive 0..+36.
int test_auto_level_holds_reference() {
    for (ValveKind k : {ValveKind::Pentode, ValveKind::Triode}) {
        for (ValveSolver s : {ValveSolver::Circuit, ValveSolver::Curve}) {
            ValveStage st(config(k, s));
            CHECK(st.prepare(kFs, 512, 2));
            for (double drive = 0.0; drive <= 36.0; drive += 6.0) {
                st.set_drive_db(drive);
                const double g = gain_db(st, dbfs(-18.0));
                std::printf("%s, auto on, drive %+.0f: level %.3f dB\n", name(k, s), drive, g);
                CHECK_LE(std::fabs(g), 1.0, "level at the reference, auto level on (dB)");
            }
        }
    }
    return 0;
}

// The reference level moves both the grid scale and the makeup: a sine at
// the reference comes back at its level, and the same sine at two
// references drives the valve differently.
int test_reference_level() {
    ValveStage st(config(ValveKind::Pentode, ValveSolver::Circuit));
    CHECK(st.prepare(kFs, 512, 2));
    st.set_drive_db(30.0);
    double at_quarter[2] = {};
    int i = 0;
    for (double ref : {-12.0, -24.0}) {
        st.set_reference_level_dbfs(ref);
        const double g = gain_db(st, dbfs(ref));
        std::printf("reference %.0f dBFS, drive +30: level %.3f dB\n", ref, g);
        CHECK_LE(std::fabs(g), 1.0, "level at the reference (dB)");
        at_quarter[i++] = gain_db(st, 0.25);
    }
    std::printf("same 0.25 sine at -12 / -24 dBFS references: %.2f / %.2f dB\n", at_quarter[0], at_quarter[1]);
    CHECK(std::fabs(at_quarter[0] - at_quarter[1]) > 3.0);
    return 0;
}

// B1: the triode circuit ignores bias, so bias must not move its level.
int test_bias_does_not_move_triode_circuit_level() {
    for (bool auto_level : {true, false}) {
        ValveStage st(config(ValveKind::Triode, ValveSolver::Circuit));
        CHECK(st.prepare(kFs, 512, 2));
        st.set_auto_level(auto_level);
        st.set_drive_db(12.0);
        const double g0 = gain_db(st, dbfs(-18.0));
        st.set_bias(1.0);
        const double g1 = gain_db(st, dbfs(-18.0));
        std::printf("triode circuit, auto %s: bias 0 %.4f dB, bias +1 %.4f dB\n", auto_level ? "on" : "off", g0, g1);
        CHECK_LE(std::fabs(g1 - g0), 0.01, "level change with bias on the triode circuit (dB)");
    }
    return 0;
}

// Sag: loud passages lower the gain, and it recovers when they stop.
int test_supply_sag() {
    ValveStage on(config(ValveKind::Pentode, ValveSolver::Circuit, true));
    ValveStage off(config(ValveKind::Pentode, ValveSolver::Circuit, false));
    for (ValveStage* st : {&on, &off}) {
        CHECK(st->prepare(kFs, 512, 2));
        st->set_auto_level(false);
        st->set_drive_db(24.0);
    }
    const double loud_drop = gain_db(on, dbfs(-6.0)) - gain_db(off, dbfs(-6.0));
    const double quiet_drop = gain_db(on, dbfs(-40.0)) - gain_db(off, dbfs(-40.0));
    // A loud second, then a quiet one: the quiet tail matches no sag.
    std::vector<float> x = valve_test::sine(1000.0, dbfs(-6.0), kFs, 48000);
    const std::vector<float> q = valve_test::sine(1000.0, dbfs(-40.0), kFs, 48000);
    x.insert(x.end(), q.begin(), q.end());
    on.reset();
    off.reset();
    const std::vector<float> yon = run(on, x), yoff = run(off, x);
    const double recovered = valve_test::db(rms(yon, 12000) / rms(yoff, 12000));
    std::printf("sag: loud %.4f dB, quiet %.5f dB, after the loud second %.5f dB\n", loud_drop, quiet_drop,
                recovered);
    CHECK_LE(loud_drop, -0.01, "gain change from sag at -6 dBFS, drive +24 (dB)");
    CHECK(loud_drop < quiet_drop);
    CHECK_LE(std::fabs(recovered), 0.01, "gain after recovery re no sag (dB)");
    return 0;
}

// The pentode solver's cost bound, counted, never timed: top drive, bias
// at both ends, 8x, full-scale programme.
int test_pentode_iteration_bound() {
    std::uint32_t worst = 0;
    for (double bias : {-1.0, 1.0}) {
        ValveStage st(config(ValveKind::Pentode, ValveSolver::Circuit));
        CHECK(st.prepare(kFs, 512, 8));
        st.set_drive_db(48.0);
        st.set_bias(bias);
        st.reset();
        std::vector<float> x = valve_test::sine(1000.0, 1.0, kFs, 4800);
        const std::vector<float> hf = valve_test::sine(9000.0, 0.5, kFs, 4800);
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * x[i] + hf[i];
        run(st, x);
        if (st.pentode_max_iterations() > worst) worst = st.pentode_max_iterations();
    }
    std::printf("pentode circuit, drive +48, bias +-1, 8x: worst %u iterations per sample\n", worst);
    CHECK(worst > 0);
    CHECK_LE(worst, 10, "pentode solver iterations per top-rate sample");
    return 0;
}

int test_process_before_prepare_is_untouched() {
    ValveStage st;
    std::vector<float> x = {0.1f, -0.2f, 0.3f, NAN};
    const std::vector<float> before = x;
    st.process(x.data(), 4);
    for (std::size_t i = 0; i < 3; ++i) CHECK(x[i] == before[i]);
    CHECK(std::isnan(x[3]));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_clean_unity_without_auto_level();
    failed += test_auto_level_holds_reference();
    failed += test_reference_level();
    failed += test_bias_does_not_move_triode_circuit_level();
    failed += test_supply_sag();
    failed += test_pentode_iteration_bound();
    failed += test_process_before_prepare_is_untouched();
    std::printf("%s (%d failed)\n", failed ? "FAIL" : "ok", failed);
    return failed ? 1 : 0;
}
