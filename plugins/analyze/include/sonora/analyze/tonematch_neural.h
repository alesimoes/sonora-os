// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match fit's trainer progress and report (ADR-0323 §5-§6,
// method ADR-0324). The UI spawns the command like ui/beat does, reads one
// progress JSON object per stdout line, and reads the report file at exit.
//
//   sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav
//                  [--dry dry.wav]                     // mode capture
//                  [--mode auto|capture|isolated|mix]  // auto: detector
//                  [--budget fast|best] [--good-enough on|off]
//                  --session DIR [--out report.json]
//
// It runs the ADR-0309 baseline, then the trainer (`tools/train.sh
// tonematch`, its progress lines relayed with the same schema), then
// verifies the exported `.nam` through the C++ kernel and writes the model
// and card into DIR/assets/tonematch/. Exit codes as ADR-0046: 0 report
// written (Not reached included), 1 the pass failed, 2 usage, 130
// cancelled (SIGTERM; the best model so far is kept only if it beats the
// baseline, and the report says "cancelled").
//
// Offline only; allocates. The reference's audio is never stored and its
// name is never parsed (ADR-0011 §5): only its sha256 reaches the card.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::analyze {

constexpr const char* kTonematchProgressSchema = "sonora.tonematch.progress/1";
constexpr int kTonematchNeuralReportSchema = 1;

// The window's progress phases (plan ai.tone_match_neural §1.2 step 6). The
// drum fit (ADR-0325 §5) runs baseline, shape, timbre, voice, verifying.
enum class FitPhase { Baseline, WarmStart, Fitting, Verifying, Shape, Timbre, Voice };
const char* fit_phase_name(FitPhase p) noexcept;
bool parse_fit_phase(std::string_view s, FitPhase& out) noexcept;

// One stdout line. `loss` is absent in the baseline phase (a search, no loss).
struct TrainerProgress {
    FitPhase phase = FitPhase::Baseline;
    long step = 0;
    long total_steps = 0;
    bool has_loss = false;
    float loss = 0.0f;
    float eta_s = 0.0f;
    std::vector<std::pair<std::string, float>> scores;  // live feature residuals
    bool beats_baseline = false;  // the best model so far scores better than B
};

// One line, no newline inside it (the reader splits on '\n').
std::string format_progress_line(const TrainerProgress& p);
// Refusals (empty = accepted): wrong schema, a step past total, negative eta.
std::vector<std::string> parse_progress_line(std::string_view line, TrainerProgress& out);

enum class FitStop { Done, GoodEnough, Cancelled, Budget };
const char* fit_stop_name(FitStop s) noexcept;
bool parse_fit_stop(std::string_view s, FitStop& out) noexcept;

// Which result the plugin keeps: never worse than the chain (ADR-0324 §3).
enum class Kept { Neural, Chain };

// A §1.1 feature row: the residual, its gate for the tier claimed, and why it
// missed when it did (shown verbatim by the window).
struct FeatureRow {
    std::string name;
    std::string unit;   // "dB", "ratio", "%"...
    float residual = 0.0f;
    float gate = 0.0f;
    bool passed = false;
    std::string reason;  // empty when passed
};

struct TonematchNeuralReport {
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;
    sonora::tonematch::Tier tier = sonora::tonematch::Tier::NotReached;
    Kept kept = Kept::Chain;
    FitStop stop = FitStop::Done;
    float baseline_score = 0.0f;  // lower is better
    bool has_model = false;       // false: no network beat or finished
    float neural_score = 0.0f;
    sonora::tonematch::ToneModelAsset model;
    std::vector<FeatureRow> features;
};

std::string format_neural_report(const TonematchNeuralReport& r);
std::vector<std::string> parse_neural_report(std::string_view text, TonematchNeuralReport& out);

}  // namespace sonora::analyze
