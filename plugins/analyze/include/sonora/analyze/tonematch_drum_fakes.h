// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fake drum trainer (ADR-0325 §7): the progress lines a Tone Match Drum
// fit prints, phase by phase, and the report it ends with, so the window
// (slice D3) and the orchestration (D1d) build before a real fit exists.
// No network, no weights, no audio.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/tonematch_drum.h"
#include "sonora/analyze/tonematch_neural_fakes.h"
#include "sonora/tonematch_drum/fakes.h"

namespace sonora::analyze::fakes {

// Baseline, Shape, Timbre, [Voice], Verifying; the network beats the
// baseline from the Timbre phase on.
inline std::vector<std::string> fake_drum_trainer_lines(bool voice = false, long steps_per_phase = 2) {
    std::vector<FitPhase> phases = {FitPhase::Baseline, FitPhase::Shape, FitPhase::Timbre};
    if (voice) phases.push_back(FitPhase::Voice);
    phases.push_back(FitPhase::Verifying);
    const long total = steps_per_phase * static_cast<long>(phases.size());
    std::vector<std::string> lines;
    long step = 0;
    for (FitPhase ph : phases)
        for (long i = 0; i < steps_per_phase; ++i, ++step) {
            TrainerProgress p;
            p.phase = ph;
            p.step = step + 1;
            p.total_steps = total;
            p.has_loss = ph != FitPhase::Baseline;
            p.loss = 1.0f / static_cast<float>(step + 1);
            p.eta_s = static_cast<float>(total - step - 1) * 3.0f;
            p.scores = {{"attack_ms", 1.0f / static_cast<float>(step + 1)},
                        {"body_db", 2.0f / static_cast<float>(step + 1)}};
            p.beats_baseline = ph != FitPhase::Baseline && ph != FitPhase::Shape;
            lines.push_back(format_progress_line(p));
        }
    return lines;
}

// A kept Timbre model, no Voice: the body pitch row is a residual, which is
// the honest answer without Voice (ADR-0326 §3).
inline TonematchDrumReport fake_drum_report(InstrumentClass cls = InstrumentClass::Kick,
                                            sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated) {
    TonematchDrumReport r;
    r.cls = cls;
    r.fit = fake_neural_report(mode);
    r.fit.features = {{"attack_rise", "ms", 0.3f, 0.5f, true, ""},
                      {"body_level", "dB", 1.1f, 1.5f, true, ""},
                      {"body_f0", "%", 15.0f, 0.0f, false,
                       "Body pitch: reference 52 Hz, your drum 61 Hz - only Voice can reach it"}};
    r.hits_used = kDefaultCleanHits;
    r.hits_excluded = 3;
    return r;
}

// The same with Voice fitted and blended (the D4 build).
inline TonematchDrumReport fake_drum_report_with_voice() {
    TonematchDrumReport r = fake_drum_report();
    r.voice_enabled = true;
    r.has_voice = true;
    r.voice = sonora::tonematch_drum::fakes::fake_voice_asset();
    r.blend = 0.4f;
    r.fit.features[2] = {"body_f0", "%", 1.5f, 3.0f, true, ""};
    return r;
}

}  // namespace sonora::analyze::fakes
