// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the neural Tone Match view-model tests share: a model that is ready
// over the chain flow's own inputs, and a fit that runs to the end with the
// outcome a test chooses. The fits are the fake runner's, so nothing here
// trains anything.
#pragma once

#include <memory>

#include "sonora/ui_tone_match/neural_fakes.h"
#include "sonora/ui_tone_match/neural_model.h"
#include "tone_match_test_support.h"

namespace sonora::ui_tone_match::test {

namespace analyze = sonora::analyze;
namespace tmc = sonora::tonematch;

struct Rig {
    ToneMatchModel base{config()};
    NeuralConfig cfg;
    std::unique_ptr<NeuralModel> nm;
    Rig() {
        cfg.free_slots = 4;
        cfg.preview_available = false;
        nm = std::make_unique<NeuralModel>(base, cfg);
        nm->set_usable_base_models(2);
    }
    void ready() { make_ready(base); }
    // A full fit to the end with the given outcome.
    void fit(const NeuralOutcome& o, bool on_cpu = false) {
        nm->begin_run(on_cpu);
        NeuralProgress p;
        p.known = true;
        p.last.phase = analyze::FitPhase::Fitting;
        p.last.step = 1240;
        p.last.total_steps = 3000;
        p.last.eta_s = 360.0f;
        nm->on_progress(p);
        nm->finish(o);
    }
};

inline NeuralOutcome report_with(tmc::Mode mode, analyze::FitStop stop, analyze::Kept kept = analyze::Kept::Neural) {
    NeuralOutcome o = fake_report_outcome(mode);
    o.report.stop = stop;
    o.report.kept = kept;
    return o;
}

}  // namespace sonora::ui_tone_match::test
