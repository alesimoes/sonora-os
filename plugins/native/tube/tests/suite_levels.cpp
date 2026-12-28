// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Tube: the range of the noise and hum controls (tube.h). Their levels at
// the modelled circuit's 10 % are held to ngspice in suite.cpp; here, that
// the top of each control is heard, and that moving one does not click.
#include "suite_levels.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/native/tube.h"

namespace sonora::native::suites::tube_levels {

namespace {

using measure::Chans;
using measure::Suite;

std::string fmt(const char* f, double a) {
    char b[96];
    std::snprintf(b, sizeof b, f, a);
    return b;
}

double db(double x) { return 20.0 * std::log10(std::fmax(x, 1e-300)); }

}  // namespace

// 100 % can be heard. The audit of 2026-12-27 measured the noise at
// -117.5 dBFS and the hum at -130.7 dBFS with the controls at their top:
// the modelled level of one quiet stage, which is now 10 % (tube.h). The
// top is +60 dB and +80 dB over it: about -57.5 and -50.7 dBFS.
void audible(Suite& s) {
    const double fs = 48000.0;
    const struct {
        const char* id;
        double over_modelled_db;
    } cases[] = {{"noise", 60.0}, {"hum", 80.0}};
    for (const auto& c : cases) {
        double level[2] = {0.0, 0.0};
        for (int top = 0; top < 2; ++top) {
            auto p = s.make();
            measure::apply(*p, {{"drive", 0.0f}, {c.id, top == 1 ? 100.0f : tube::kModelledLevelPercent}, {"mix", 100.0f}});
            p->prepare(fs, 128, 1);
            const Chans y = measure::render(*p, measure::silence(fs, 3.0, 1));
            level[top] = db(measure::rms(y[0], static_cast<std::size_t>(fs)));
        }
        const std::string name = c.id;
        s.check_le(name + " 100 %, silence in: -65 dBFS - level (audible)", -65.0 - level[1], 0.0, "dB",
                   fmt("%.1f dBFS rms", level[1]) + fmt("; %.1f dBFS at the modelled 10 %%", level[0]));
        s.check_le(name + " 100 %: level, under the programme", level[1], -40.0, "dBFS");
        // The noise goes through the stage, still far inside its linear
        // range at this level; 2 s of it estimates its level within 0.1 dB.
        s.check_le(name + ": |100 % over the modelled 10 % - " + fmt("%.0f", c.over_modelled_db) + "|",
                   std::fabs(level[1] - level[0] - c.over_modelled_db), 0.5, "dB");
    }
}

// A step of either level is a ramp at the output. The common zipper sweep
// cannot say so any more: it reads energy above 5 kHz as a step, and an
// audible noise or ripple is energy above 5 kHz by itself (the sweep's bar
// here is -94 dBFS). So the step is measured directly: the level jumps from
// 0 to 100 % in one event on silence, and the first 5 ms after it (half a
// 100 Hz ripple period) must hold under a tenth of the settled rms. An
// unsmoothed level gives the settled rms at once, a ratio near 1; the 20 ms
// smoother through the control's power law gives under 0.01.
void step_is_a_ramp(Suite& s) {
    const double fs = 48000.0;
    for (const char* id : {"noise", "hum"}) {
        auto p = s.make();
        measure::apply(*p, {{"drive", 0.0f}, {"mix", 100.0f}});
        p->prepare(fs, 128, 1);
        const std::uint64_t at = static_cast<std::uint64_t>(0.25 * fs);
        const std::vector<measure::Event> ev = {{at, measure::param_index(*p, id), 100.0f}};
        const Chans y = measure::render(*p, measure::silence(fs, 2.0, 1), ev);
        const std::size_t start = static_cast<std::size_t>(at) + p->latency();
        // Up to the event itself: the hum enters after the oversampler, so it
        // starts on the event's own sample, ahead of the signal's latency.
        const double before = measure::peak(y[0], 0, static_cast<std::size_t>(at));
        const double first = measure::rms(y[0], start, start + static_cast<std::size_t>(0.005 * fs));
        const double settled = measure::rms(y[0], static_cast<std::size_t>(fs));
        const std::string name = id;
        s.check_le(name + " stepped 0 -> 100 %: peak before the step", before, 1e-12, "FS");
        s.check_le(name + " stepped 0 -> 100 %: rms of the first 5 ms / settled rms", first / settled, 0.1, "",
                   fmt("settled %.1f dBFS", db(settled)));
    }
}

}  // namespace sonora::native::suites::tube_levels
