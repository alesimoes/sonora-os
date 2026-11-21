// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fake trainer for the neural Tone Match contract (ADR-0323): the progress
// lines a fit prints, phase by phase, and the report it ends with, so the UI
// (slice N3) and the orchestration (N1c) build before a real fit exists.
// No network, no weights, no audio.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/tonematch_neural.h"
#include "sonora/tonematch/fakes.h"

namespace sonora::analyze::fakes {

// `steps_per_phase` lines per phase, in phase order; the loss falls, the
// network beats the baseline from the second half of the fitting phase.
inline std::vector<std::string> fake_trainer_lines(long steps_per_phase = 3) {
    std::vector<std::string> lines;
    const long total = steps_per_phase * 4;
    long step = 0;
    for (FitPhase ph : {FitPhase::Baseline, FitPhase::WarmStart, FitPhase::Fitting, FitPhase::Verifying})
        for (long i = 0; i < steps_per_phase; ++i, ++step) {
            TrainerProgress p;
            p.phase = ph;
            p.step = step + 1;
            p.total_steps = total;
            p.has_loss = ph != FitPhase::Baseline;
            p.loss = 1.0f / static_cast<float>(step + 1);
            p.eta_s = static_cast<float>(total - step - 1) * 2.0f;
            p.scores = {{"spectrum_db", 2.0f / static_cast<float>(step + 1)}};
            p.beats_baseline = ph == FitPhase::Verifying || (ph == FitPhase::Fitting && 2 * i >= steps_per_phase);
            lines.push_back(format_progress_line(p));
        }
    return lines;
}

inline TonematchNeuralReport fake_neural_report(sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated) {
    TonematchNeuralReport r;
    r.mode = mode;
    r.tier = sonora::tonematch::ceiling(mode);
    r.kept = Kept::Neural;
    r.stop = FitStop::GoodEnough;
    r.baseline_score = 0.41f;
    r.has_model = true;
    r.neural_score = 0.12f;
    r.model = sonora::tonematch::fakes::fake_asset();
    r.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""},
                  {"harmonics_h2_h7", "dB", 2.6f, 2.0f, false, "Distortion: residual 2.6 dB - beyond what the model reached"}};
    return r;
}

}  // namespace sonora::analyze::fakes
