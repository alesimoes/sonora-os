// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test and fake-engine seams of the Tone Match Drum window: a runner that
// plays a script instead of spawning the analyzer, and builders for a drum
// chain, its residuals and the hit maps. Offline only; allocates.
#pragma once

#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/drum_profiles.h"
#include "sonora/ui_tone_match/drum_runner.h"
#include "sonora/ui_tone_match/tone_match_fakes.h"

namespace sonora::ui_tone_match {

class FakeDrumRunner final : public DrumRunner {
public:
    bool start(const DrumRequest& r, std::string& error) override {
        last_request = r;
        ++starts;
        if (!start_error.empty()) {
            error = start_error;
            return false;
        }
        cancelled = false;
        return true;
    }
    bool poll(DrumProgress& progress, DrumOutcome& out) override {
        if (!steps.empty()) {
            progress = steps.front();
            steps.pop_front();
            return false;
        }
        out = outcome;
        if (cancelled) out.kind = DrumOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled = true; }

    std::string start_error;
    std::deque<DrumProgress> steps;
    DrumOutcome outcome;
    DrumRequest last_request;
    int starts = 0;
    bool cancelled = false;
};

// Every row the class's profile tolerates, each at `ratio` x its tolerance.
inline std::vector<analyze::FeatureResidual> drum_residuals(analyze::InstrumentClass cls, double ratio) {
    std::vector<analyze::FeatureResidual> out;
    for (const auto& t : analyze::drum_tolerances(cls))
        out.push_back(make_residual(t.family, t.value, ratio * t.tolerance, t.tolerance));
    return out;
}

// gate, eq, transient, compressor, saturator, eq: the profile's template.
inline analyze::ChainProposal drum_proposal(analyze::InstrumentClass cls, double ratio) {
    using analyze::ProposalStep;
    analyze::ChainProposal p;
    auto step = [](const char* id, std::vector<analyze::ProposalParam> params) {
        ProposalStep s;
        s.plugin_id = id;
        s.params = std::move(params);
        return s;
    };
    p.steps.push_back(step("gate", {{"threshold", -42.0}, {"range", -30.0}, {"attack", 0.5}, {"hold", 40.0}, {"release", 120.0}}));
    p.steps.push_back(step("eq", {{"bell1_freq", 60.0}, {"bell1_gain", 3.0}, {"bell2_freq", 400.0}, {"bell2_gain", -4.0}}));
    p.steps.push_back(step("transient", {{"attack", 4.0}, {"sustain", -3.0}}));
    p.steps.push_back(step("compressor", {{"threshold", -18.0}, {"ratio", 4.0}, {"attack", 10.0}, {"release", 80.0}}));
    p.steps.push_back(step("saturator", {{"drive", 6.0}, {"mode", 0.0}}));
    p.steps.push_back(step("eq", {{"bell1_freq", 5000.0}, {"bell1_gain", 1.5}}));
    p.residuals = drum_residuals(cls, ratio);
    return p;
}

// `used` used hits 0.5 s apart from 1 s, then `unused` excluded ones.
inline analyze::HitMap drum_hit_map(analyze::InstrumentClass cls, int used, int unused) {
    analyze::HitMap m;
    m.cls = cls;
    m.window_ms = analyze::hit_window_ms(cls);
    float t = 1.0f;
    for (int i = 0; i < used + unused; ++i, t += 0.5f) {
        analyze::Hit h;
        h.onset_s = t;
        h.peak_db = -6.0f - static_cast<float>(i);
        h.used = i < used;
        if (!h.used) h.reason = "cymbal crash in the window";
        m.hits.push_back(std::move(h));
    }
    return m;
}

inline DrumOutcome drum_report_outcome(analyze::InstrumentClass cls, double ratio,
                                       sonora::tonematch::Tier tier = sonora::tonematch::Tier::Matched,
                                       sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated) {
    DrumOutcome o;
    o.kind = DrumOutcome::Kind::Report;
    DrumResult& r = o.result;
    r.report.cls = cls;
    r.report.fit.mode = mode;
    r.report.fit.tier = tier;
    r.report.fit.kept = analyze::Kept::Chain;
    r.report.fit.stop = analyze::FitStop::GoodEnough;
    r.report.hits_used = 8;
    r.chain = drum_proposal(cls, ratio);
    r.owner_hits = drum_hit_map(cls, 8, 2);
    r.reference_hits = drum_hit_map(cls, 8, 1);
    return o;
}

}  // namespace sonora::ui_tone_match
