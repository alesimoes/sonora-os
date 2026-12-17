// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono under the common harness checks (non-finite input, reset,
// denormals, zipper, golden, CPU) plus what the common sweep cannot see: its
// tone is centred, so the side-width and frequency sweeps run again on a
// side-only tone, and the reported latency is held at 0. The behaviour
// (mono fold, transparency, response per slope, defaults, automation, heap)
// is test_bass_mono.cpp.
#include <cmath>
#include <string>

#include "sonora/measure/measure.h"
#include "sonora/native/bass_mono.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Suite;

Chans side_tone(double fs, double f, double dbfs, double seconds) {
    Chans x = measure::sine(fs, f, dbfs, seconds);
    for (auto& v : x[1]) v = -v;
    return x;
}

void zipper_side(Suite& s) {
    const double fs = 48000.0;
    Chans in = side_tone(fs, 100.0, -6.0, 3.25);
    const auto fade = static_cast<std::size_t>(0.01 * fs);
    for (auto& ch : in) {
        for (std::size_t i = 0; i < fade; ++i) ch[i] *= static_cast<float>(0.5 - 0.5 * std::cos(3.14159265358979 * i / fade));
    }
    for (const char* id : {"freq", "width_low", "width_high"}) {
        auto p = s.make();
        // Widths apart, so the crossover is in the path while it is swept.
        measure::apply(*p, {{"width_low", 30.0f}, {"width_high", 100.0f}});
        p->prepare(fs, 128, 2);
        const std::uint32_t idx = measure::param_index(*p, id);
        const native::ParamInfo& info = p->descriptor().params[idx];
        std::vector<measure::Event> ev;
        const std::uint64_t start = static_cast<std::uint64_t>(0.25 * fs);
        for (std::uint64_t f = start; f < in[0].size(); f += 128) {
            const double t = static_cast<double>(f - start) / fs;
            const double n = t < 0.5 ? 0.5 - t : (t < 1.5 ? t - 0.5 : 1.0 - (t - 1.5));
            ev.push_back({f, idx, static_cast<float>(native::from_normalized(info, std::fmin(1.0, std::fmax(0.0, n))))});
        }
        const Chans out = measure::render(*p, in, ev);
        double worst = 0.0;
        for (const auto& ch : out) worst = std::fmax(worst, measure::hf_residue_peak(ch, fs, start));
        s.check_le(std::string("zipper, side tone: full-range sweep of '") + id + "', HF residue peak",
                   measure::to_db(worst), s.bar("zipper_dbfs"), "dBFS");
    }
}

}  // namespace

measure::Config bass_mono_golden_config() {
    return {{"freq", 150.0f}, {"slope", 1.0f}, {"width_low", 25.0f}, {"width_high", 130.0f}};
}

int bass_mono(const measure::Args& args) {
    Suite s("bass_mono", [] { return make_bass_mono(); }, args);
    zipper_side(s);
    for (double fs : measure::kRates) {
        auto p = s.make();
        p->prepare(fs, 128, 2);
        s.check_le("latency reported (no look-ahead, no buffering), " + std::to_string(static_cast<int>(fs)) + " Hz",
                   static_cast<double>(p->latency()), 0.0, "samples");
    }
    measure::check_common(s, bass_mono_golden_config(), {});
    return s.finish();
}

}  // namespace sonora::native::suites
