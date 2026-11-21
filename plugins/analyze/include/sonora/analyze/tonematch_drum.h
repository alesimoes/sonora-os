// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum fit: its command, trainer arguments and report
// (ADR-0325 §5-§6, method ADR-0326). It extends the neural Tone Match
// contract (tonematch_neural.h, ADR-0323): the same progress line schema
// with the phases baseline -> shape -> timbre -> [voice] -> verifying, the
// same report plus the drum keys.
//
//   sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E
//                  --track owner.wav [--track-region S:E]
//                  [--print print.wav]                 // case C: same hits, processed
//                  [--mode auto|capture|isolated|mix] [--isolate hpss|ml]
//                  [--voice on|off]                    // off by default (ADR-0327)
//                  [--budget fast|best] [--good-enough on|off]
//                  --session DIR [--out report.json]
//
// Exit codes as ADR-0046 and tonematch-neural: 0 report written (Not
// reached included), 1 failed (too few clean hits says so and suggests
// another region), 2 usage, 130 cancelled. Offline only; allocates. Only
// the reference's sha256 is kept; its name is never parsed (ADR-0011 §5).
//
// The trainer (`tools/train.sh drumtone`, slice D1) is spawned with
// drum_trainer_args(); it prints progress lines (format_progress_line) and
// writes its outputs into --out.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tonematch_neural.h"
#include "sonora/tonematch_drum/voice_asset.h"

namespace sonora::analyze {

constexpr int kTonematchDrumReportSchema = 1;

enum class FitBudget { Fast, Best };

struct DrumTrainerRequest {
    InstrumentClass cls = InstrumentClass::Kick;
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;
    std::string owner_hits;      // hit map JSON of the owner's track
    std::string reference_hits;  // hit map JSON of the reference
    std::string owner_audio;     // the owner's region, 48 kHz mono wav
    std::string reference_audio; // the isolated reference region (temp; never stored)
    std::string print_audio;     // case C only: the processed print of the same hits
    std::string baseline;        // the CMA-ES proposal JSON (Shape's warm start)
    bool voice = false;
    FitBudget budget = FitBudget::Fast;
    bool good_enough = true;
    std::string out_dir;
};

// Refusals (empty = accepted): Guitar class, a missing path, a print outside
// case C or none in case C, voice with mode mix (no f0 gate to fit to).
std::vector<std::string> validate_trainer_request(const DrumTrainerRequest& r);
// The argument vector after `tools/train.sh` (first element "drumtone").
std::vector<std::string> drum_trainer_args(const DrumTrainerRequest& r);

struct TonematchDrumReport {
    InstrumentClass cls = InstrumentClass::Kick;
    TonematchNeuralReport fit;    // mode, tier, kept, scores, Timbre model, feature rows
    int hits_used = 0;
    int hits_excluded = 0;
    bool voice_enabled = false;   // the owner turned Voice on for this fit
    bool has_voice = false;       // a Voice was fitted and kept
    sonora::tonematch_drum::VoiceAsset voice;
    float blend = 0.0f;           // 0..1, the share the window shows
};

std::string format_drum_report(const TonematchDrumReport& r);
// Everything parse_neural_report refuses, plus: class Guitar, fewer than
// kMinCleanHits used hits, blend outside [0, 1], a blend without a voice, a
// voice without voice_enabled, an invalid voice asset.
std::vector<std::string> parse_drum_report(std::string_view text, TonematchDrumReport& out);

}  // namespace sonora::analyze
