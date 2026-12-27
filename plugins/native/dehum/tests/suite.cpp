// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS De-Hum against its bars (ADR-0370): hum reduction at every harmonic to
// 8 kHz, static and drifting, 50 and 60 Hz, hum alone and under a guitar;
// the notes and the pick attacks left alone; the null with no hum; Auto
// choosing the mains; and the checks every processor passes (latency,
// non-finite input, reset, denormals, zipper, golden, CPU).
#include "suite_common.h"

namespace sonora::native::suites {

measure::Config dehum_golden_config() {
    // Track by name: the default is Notch since the audit of 2026-12-27, and the
    // golden files are Track's.
    return {{"mains", 2.0f}, {"depth", 40.0f}, {"adapt", 1.0f}, {"mode", 0.0f}};
}

int dehum(const measure::Args& args) {
    using namespace dehum_tests;
    // Every case measures Track unless it says {"mode", 1}: Notch is the
    // plugin's default, checked by new_insert() on an untouched instance.
    Suite s("dehum", [] {
        auto p = make_dehum();
        measure::set(*p, "mode", 0.0f);
        return p;
    }, args);
    removal(s);
    preservation(s);
    control(s);
    real_stem(s);
    const Config golden = dehum_golden_config();
    // Track at the default and Notch, mono and stereo through the harness's
    // own latency check (it prepares stereo; mono is in preservation()).
    measure::check_latency(s, {{"track", {{"mains", 2.0f}}},
                               {"notch", {{"mains", 2.0f}, {"mode", 1.0f}}}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden, " (Track)");
    Config notch = golden;
    notch.push_back({"mode", 1.0f});
    measure::check_zipper(s, notch, " (Notch)");
    measure::check_golden(s, golden);
    // The CPU class is held on the signal the plugin exists for: a guitar
    // with hum on it, the hum locked.
    {
        humtest::Spec sp;
        sp.seconds = std::max(5.0, args.cpu_seconds);
        sp.f0_end = sp.f0_start;
        sp.guitar_dbfs = -30.0;
        const humtest::Signal sig = humtest::make(sp);
        measure::check_cpu_on(s, golden, to_chans(sig), " (Track, hum locked)");
        measure::check_cpu_on(s, notch, to_chans(sig), " (Notch)");
        Config acquiring = {{"mains", 0.0f}, {"depth", 40.0f}};
        measure::check_cpu_on(s, acquiring, to_chans(sig), " (Track, Auto, hum locked)");
    }
    return s.finish();
}

}  // namespace sonora::native::suites
