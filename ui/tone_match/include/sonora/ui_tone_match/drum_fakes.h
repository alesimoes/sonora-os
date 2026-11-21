// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test and fake-engine builders for the Tone Match Drum window: outcomes
// over the contract's fake trainer report and plugin state, so every state
// of the spec is reachable without an analyzer. Offline only; allocates.
#pragma once

#include "sonora/analyze/hit_features_fakes.h"
#include "sonora/analyze/tonematch_drum_fakes.h"
#include "sonora/tonematch_drum/fakes.h"
#include "sonora/ui_tone_match/drum_runner.h"

namespace sonora::ui_tone_match {

// The six natives of the ADR-0311 chain, at plausible values.
inline analyze::ChainProposal fake_native_drum_chain() {
    using analyze::ProposalStep;
    analyze::ChainProposal p;
    auto step = [&](const char* id, std::vector<analyze::ProposalParam> params) {
        ProposalStep s;
        s.plugin_id = id;
        s.params = std::move(params);
        p.steps.push_back(std::move(s));
    };
    step("gate", {{"threshold", -40.0}, {"release", 120.0}});
    step("eq", {{"bell1_freq", 60.0}, {"bell1_gain", 2.0}});
    step("transient", {{"attack", 4.0}, {"sustain", -2.0}});
    step("compressor", {{"threshold", -18.0}, {"ratio", 4.0}});
    step("saturator", {{"drive", 6.0}});
    step("eq", {{"bell1_freq", 3000.0}, {"bell1_gain", 1.5}});
    return p;
}

// A finished fit: the contract's fake report (a kept Timbre model, the body
// pitch a residual) and the fake fitted state.
inline DrumRunOutcome fake_drum_outcome(analyze::InstrumentClass cls = analyze::InstrumentClass::Kick,
                                        tonematch::Mode mode = tonematch::Mode::Isolated) {
    DrumRunOutcome o;
    o.kind = DrumRunOutcome::Kind::Report;
    o.report = analyze::fakes::fake_drum_report(cls, mode);
    o.state = tonematch_drum::fakes::fake_state(cls == analyze::InstrumentClass::Snare
                                                    ? tonematch_drum::DrumClass::Snare
                                                    : tonematch_drum::DrumClass::Kick);
    o.native_chain = fake_native_drum_chain();
    return o;
}

// One progress line of `phase`, step k of n.
inline DrumRunProgress fake_drum_progress(analyze::FitPhase phase, long step, long total) {
    DrumRunProgress p;
    p.known = true;
    p.line.phase = phase;
    p.line.step = step;
    p.line.total_steps = total;
    p.line.scores = {{"attack_ms", 0.8f}, {"body_db", 1.4f}};
    return p;
}

}  // namespace sonora::ui_tone_match
