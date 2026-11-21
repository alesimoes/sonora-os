// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>

#include "drum_dsp.h"
#include "drum_hit_features.h"
#include "drum_pipeline.h"

namespace sonora::analyze::drum {
namespace {

ProposalStep step(const char* plugin, std::vector<ProposalParam> params) {
    ProposalStep s;
    s.plugin_id = plugin;
    s.params = std::move(params);
    return s;
}

ProposalStep eq_step(const double freqs[4]) {
    std::vector<ProposalParam> p;
    for (int b = 1; b <= 4; ++b) {
        const std::string n = "bell" + std::to_string(b);
        p.push_back({n + "_on", 1.0});
        p.push_back({n + "_freq", freqs[b - 1]});
        p.push_back({n + "_gain", 0.0});
    }
    return step("eq", std::move(p));
}

}  // namespace

bool DrumFeatureExtractor::extract(const MonoBuffer& audio, const InstrumentProfile&, FeatureSet& out,
                                   std::string& error) {
    if (audio.samples.empty() || onsets_.empty()) {
        error = "drum: nothing to measure";
        return false;
    }
    out = measure_hits(audio.samples, onsets_, cls_);
    return true;
}

ChainProposal drum_seed_chain(InstrumentClass cls) {
    // Bells spread over the drum's range: low to high, so the search starts
    // with a band near every feature it can move.
    static const double kPre[2][4] = {{60.0, 250.0, 2500.0, 8000.0}, {150.0, 400.0, 3000.0, 8000.0}};
    static const double kPost[2][4] = {{100.0, 500.0, 4000.0, 10000.0}, {200.0, 800.0, 5000.0, 10000.0}};
    const int k = cls == InstrumentClass::Snare ? 1 : 0;
    ChainProposal c;
    // Gate threshold at the bottom, compressor ratio 1 and threshold 0 dB,
    // transient and saturator at zero: the seed passes the hit as it is.
    c.steps.push_back(step("gate", {{"threshold", -70.0}, {"range", -20.0}, {"attack", 0.5}, {"hold", 20.0}, {"release", 100.0}}));
    c.steps.push_back(eq_step(kPre[k]));
    c.steps.push_back(step("transient", {{"attack", 0.0}, {"sustain", 0.0}}));
    c.steps.push_back(step("compressor", {{"threshold", 0.0}, {"ratio", 1.0}, {"attack", 10.0}, {"release", 150.0}}));
    c.steps.push_back(step("saturator", {{"drive", 0.0}, {"mode", 0.0}, {"quality", 0.0}}));
    c.steps.push_back(eq_step(kPost[k]));
    return c;
}

HitReel make_hit_reel(const std::vector<float>& x, const std::vector<std::size_t>& onsets, InstrumentClass cls) {
    const std::size_t lead = 4800, tail = 4800, fade = 960;
    const std::size_t window = static_cast<std::size_t>(hit_window_ms(cls) * 1e-3 * kRate);
    HitReel r;
    r.audio.sample_rate = kRate;
    for (std::size_t o : onsets) {
        if (o < lead || o + window + tail > x.size()) continue;
        const std::size_t first = o - lead, len = lead + window + tail;
        const std::size_t base = r.audio.samples.size();
        r.audio.samples.insert(r.audio.samples.end(), x.begin() + static_cast<std::ptrdiff_t>(first),
                               x.begin() + static_cast<std::ptrdiff_t>(first + len));
        for (std::size_t i = 0; i < fade; ++i) {
            const float g = float(i) / float(fade);
            r.audio.samples[base + i] *= g;
            r.audio.samples[base + len - 1 - i] *= g;
        }
        r.onsets.push_back(base + lead);
    }
    return r;
}

}  // namespace sonora::analyze::drum
