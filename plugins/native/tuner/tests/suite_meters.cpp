// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tuner's meters against a note whose pitch is known: the pitch heard,
// the note it is pulled to, the correction, and nothing once the voice ends.
#include <cmath>

#include "sonora/measure/measure.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/tuner.h"
#include "suite_parts.h"

namespace sonora::native::suites {

namespace {

plugin::TelemetrySnapshot read(measure::Suite& s, Processor& p) {
    plugin::TelemetrySnapshot snap;
    if (!dynamic_cast<ProcessorBase&>(p).telemetry().block().read(snap)) s.fail("the tuner published no frame");
    return snap;
}

}  // namespace

void tuner_meters(measure::Suite& s) {
    const double fs = 48000.0;
    // A3 is MIDI 57; 30 cents over it, with a few harmonics as a voice has.
    const double f0 = 220.0 * std::exp2(30.0 / 1200.0);
    measure::Chans x = measure::sine(fs, f0, -18.0, 1.5);
    for (int h = 2; h <= 6; ++h) {
        const measure::Chans y = measure::sine(fs, h * f0, -18.0 - 6.0 * std::log2(h), 1.5);
        for (std::size_t c = 0; c < 2; ++c) {
            for (std::size_t i = 0; i < x[c].size(); ++i) x[c][i] += y[c][i];
        }
    }
    auto p = s.make();
    measure::apply(*p, {{"scale", 0.0f}, {"speed", 20.0f}, {"amount", 100.0f}, {"range", 1.0f}});
    p->prepare(fs, 128, 2);
    measure::render(*p, x);
    const plugin::TelemetrySnapshot sung = read(s, *p);
    s.check_le("meters: pitch heard, A3 +30 cents, |error|", 100.0 * std::fabs(sung.meters[2] - 57.30), 2.0, "cents");
    s.check("meters: target note", sung.meters[3], 57.0, sung.meters[3] == 57.0f, "MIDI");
    s.check_le("meters: correction against -30 cents, |error|", std::fabs(sung.meters[4] + 30.0), 2.0, "cents");
    // Past the hold and the release.
    measure::render(*p, measure::silence(fs, 1.0));
    const plugin::TelemetrySnapshot quiet = read(s, *p);
    const bool none = quiet.meters[2] == tuner::kNoNote && quiet.meters[3] == tuner::kNoNote && quiet.meters[4] == 0.0f;
    s.check("meters: after the voice, no note and no correction", none ? 0.0 : 1.0, 0.0, none, "");
}

}  // namespace sonora::native::suites
