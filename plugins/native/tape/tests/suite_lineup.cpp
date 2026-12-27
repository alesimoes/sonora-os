// SPDX-License-Identifier: GPL-3.0-or-later
//
// Both controls are gain staging around the same tape, so each is held to the
// render it must equal: line-up -12 is Drive 6 dB lower with Output 6 dB
// higher; the link at Drive d is Output lowered by d - 6.
#include "suite_lineup.h"

#include <cmath>
#include <string>

#include "sonora/native/tape.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;

double difference(measure::Suite& s, const Config& a, const Config& b) {
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 1000.0, -6.0, 0.5);
    auto p = s.make();
    auto q = s.make();
    measure::apply(*p, a);
    measure::apply(*q, b);
    p->prepare(fs, 128, 2);
    q->prepare(fs, 128, 2);
    const Chans y = measure::render(*p, x);
    const Chans z = measure::render(*q, x);
    double err = 0.0;
    for (std::size_t i = 0; i < y[0].size(); ++i) err = std::fmax(err, std::fabs(y[0][i] - z[0][i]));
    return err;
}

}  // namespace

void lineup_and_link(measure::Suite& s) {
    s.check_le("line-up -12 dBFS = drive 6 dB lower, output 6 dB higher",
               difference(s, {{"drive", 12.0f}, {"output", -6.0f}, {"lineup", 2.0f}},
                          {{"drive", 6.0f}, {"output", 0.0f}}),
               1e-6, "FS");
    s.check_le("drive/output link at drive 12 = output lowered by 6 dB",
               difference(s, {{"drive", 12.0f}, {"output", -6.0f}, {"link", 1.0f}},
                          {{"drive", 12.0f}, {"output", -12.0f}}),
               1e-6, "FS");
    s.check_le("drive/output link at the default drive changes nothing",
               difference(s, {{"drive", 6.0f}, {"link", 1.0f}}, {{"drive", 6.0f}}), 0.0, "FS");
}

}  // namespace sonora::native::suites
