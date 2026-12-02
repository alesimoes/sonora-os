// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A against quality.json: neutrality at minimum reduction, the flat
// response below the threshold, the reduction rising with peak reduction,
// a hot input that stays finite, and the checks every processor runs. The
// circuit's own bars (gain, response, distortion, the side chain's corner
// and cell dynamics) are held by dsp_as2a_audio and dsp_as2a_sidechain; the
// loop against a per-sample reference and the parameter behaviour are
// native_as2a_loop and native_as2a_params.
#include <cmath>
#include <string>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/as2a.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;

// One channel of a tone through the processor at gain 0 dB and mix 100 %.
Chans run(Suite& s, const Config& c, const Chans& x) {
    auto p = s.make();
    measure::apply(*p, {{"gain", 0.0f}, {"mix", 100.0f}});
    measure::apply(*p, c);
    p->prepare(kFs, 128, static_cast<std::uint32_t>(x.size()));
    return measure::render(*p, x);
}

// Gain of the tone through the processor, dB, over the second half.
double tone_gain_db(Suite& s, const Config& c, double hz, double dbfs, double seconds) {
    const Chans x = measure::sine(kFs, hz, dbfs, seconds, 1);
    const Chans y = run(s, c, x);
    const std::size_t from = x[0].size() / 2;
    return measure::to_db(measure::rms(y[0], from) / measure::rms(x[0], from));
}

void neutrality(Suite& s) {
    const double g = tone_gain_db(s, {{"peak_reduction", 0.0f}}, 1000.0, -40.0, 1.0);
    s.check_le("minimum reduction, 1 kHz at -40 dBFS: |gain|", std::fabs(g), s.bar("neutral_db"), "dB");
}

void response(Suite& s) {
    const Config c = {{"peak_reduction", 0.0f}};
    const double ref = tone_gain_db(s, c, 1000.0, -30.0, 1.0);
    double worst = 0.0;
    for (double hz : {30.0, 100.0, 5000.0, 15000.0})
        worst = std::fmax(worst, std::fabs(tone_gain_db(s, c, hz, -30.0, 1.0) - ref));
    s.check_le("minimum reduction, -30 dBFS: response 30 Hz to 15 kHz about 1 kHz", worst, s.bar("response_db"), "dB");
}

// The reduction of a 1 kHz tone at -12 dBFS after a few seconds, dB (positive).
double reduction_db(Suite& s, float peak_reduction) {
    return -tone_gain_db(s, {{"peak_reduction", peak_reduction}}, 1000.0, -12.0, 3.0);
}

void reduction_rises(Suite& s) {
    const double r30 = reduction_db(s, 30.0f), r60 = reduction_db(s, 60.0f), r100 = reduction_db(s, 100.0f);
    s.info("reduction at peak reduction 30 / 60 / 100 %, -12 dBFS", r100, "dB");
    s.check_le("reduction: 30 % less than 60 % by the margin", r30 - r60, -s.bar("rise_db"), "dB");
    s.check_le("reduction: 60 % less than 100 % by the margin", r60 - r100, -s.bar("rise_db"), "dB");
}

void hot_input(Suite& s) {
    const Chans x = measure::noise(kFs, 0.0, 1.0, 7, 1);
    const Chans y = run(s, {{"peak_reduction", 100.0f}, {"gain", 24.0f}}, x);
    double bad = 0.0;
    for (float v : y[0]) bad += std::isfinite(v) ? 0.0 : 1.0;
    s.check_le("hot noise, +24 dB gain, full reduction: non-finite samples", bad, 0.0, "samples");
}

}  // namespace

measure::Config as2a_golden_config() {
    return {{"peak_reduction", 85.0f}, {"gain", 3.0f}, {"mode", 0.0f}, {"sc_hp", 1.0f}};
}

int as2a(const measure::Args& args) {
    Suite s("as2a", [] { return make_as2a(); }, args);
    neutrality(s);
    response(s);
    reduction_rises(s);
    hot_input(s);
    measure::check_common(s, as2a_golden_config(), {{"default", {}}});
    return s.finish();
}

}  // namespace sonora::native::suites
