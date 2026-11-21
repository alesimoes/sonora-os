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

// Four bells, parked at `freqs`. `searched`: their frequency and gain are
// listed, so the search moves them; otherwise only "on" is listed and the
// stage stays neutral (every bell at the plugin's own 0 dB).
ProposalStep eq_step(const double freqs[4], bool searched) {
    std::vector<ProposalParam> p;
    for (int b = 1; b <= 4; ++b) {
        const std::string n = "bell" + std::to_string(b);
        p.push_back({n + "_on", 1.0});
        if (!searched) continue;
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

namespace {

// The four places where the owner's averaged hit spectrum is furthest from the
// reference's (after the level difference is taken out), as post-EQ bells: a
// matching-EQ start (the usual first move of a human matching two drums) so
// the search spends its evaluations on the dynamics, the saturator and the
// refinement of the bells, not on finding them in 16 dimensions.
void seed_post_eq(ChainProposal& c, const FeatureSet& reference, const FeatureSet& owner) {
    const FeatureValue* r = reference.find("hit_spectrum", "fine_db");
    const FeatureValue* o = owner.find("hit_spectrum", "fine_db");
    if (!r || !o || !r->valid || !o->valid || r->values.size() != o->values.size() || r->values.empty()) return;
    const std::size_t n = r->values.size();
    std::vector<double> d(n);
    double mean = 0.0;
    for (std::size_t i = 0; i < n; ++i) mean += (d[i] = r->values[i] - o->values[i]);
    mean /= double(n);
    std::vector<double> sm(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        double s = 0.0;
        int k = 0;
        for (int j = -2; j <= 2; ++j) {
            const long at = long(i) + j;
            if (at >= 0 && at < long(n)) s += d[std::size_t(at)] - mean, ++k;
        }
        sm[i] = s / k;
    }
    struct Peak {
        double hz, gain;
    };
    std::vector<Peak> peaks;
    std::vector<bool> taken(n, false);
    for (int pk = 0; pk < 4; ++pk) {
        std::size_t best = n;
        for (std::size_t i = 0; i < n; ++i)
            if (!taken[i] && (best == n || std::fabs(sm[i]) > std::fabs(sm[best]))) best = i;
        if (best == n) break;
        for (std::size_t i = best > 7 ? best - 7 : 0; i < std::min(n, best + 8); ++i) taken[i] = true;
        peaks.push_back({kHitLowHz * std::pow(2.0, (double(best) + 0.5) / 12.0), std::max(-12.0, std::min(12.0, sm[best]))});
    }
    std::sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.hz < b.hz; });
    ProposalStep& eq = c.steps[1];
    for (std::size_t b = 0; b < peaks.size(); ++b)
        for (ProposalParam& p : eq.params) {
            const std::string n_ = "bell" + std::to_string(b + 1);
            if (p.id == n_ + "_freq") p.value = peaks[b].hz;
            if (p.id == n_ + "_gain") p.value = peaks[b].gain;
        }
}

}  // namespace

ChainProposal drum_seed_chain(InstrumentClass cls, const FeatureSet* reference, const FeatureSet* owner) {
    // Bells spread over the drum's range: low to high, so the search starts
    // with a band near every feature it can move.
    static const double kPre[2][4] = {{60.0, 250.0, 2500.0, 8000.0}, {150.0, 400.0, 3000.0, 8000.0}};
    static const double kPost[2][4] = {{100.0, 500.0, 4000.0, 10000.0}, {200.0, 800.0, 5000.0, 10000.0}};
    const int k = cls == InstrumentClass::Snare ? 1 : 0;
    ChainProposal c;
    // Gate threshold at the bottom, compressor ratio 1 and threshold 0 dB,
    // transient and saturator at zero: the seed passes the hit as it is.
    // 17 dimensions, not 29: CMA-ES at the plan's 400-evaluation cap did not
    // converge on 29 (measured: a decay 30 % off and a spectrum 2 dB off). The
    // pre EQ is a neutral stage nothing searches, the gate and compressor keep
    // their times, and the post EQ is where the spectra say the bells belong.
    c.steps.push_back(step("gate", {{"threshold", -70.0}, {"hold", 20.0}, {"release", 100.0}}));
    c.steps.push_back(eq_step(kPre[k], true));
    c.steps.push_back(step("transient", {{"attack", 0.0}, {"sustain", 0.0}}));
    c.steps.push_back(step("compressor", {{"threshold", 0.0}, {"ratio", 1.0}}));
    c.steps.push_back(step("saturator", {{"drive", 0.0}, {"mode", 0.0}, {"quality", 0.0}}));
    c.steps.push_back(eq_step(kPost[k], false));
    if (reference && owner) seed_post_eq(c, *reference, *owner);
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
