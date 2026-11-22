// SPDX-License-Identifier: GPL-3.0-or-later
//
// The seam between `sonora-analyze tonematch-neural` and the trainer
// (`tools/train.sh tonematch`, ADR-0323 §5, plan ai.tone_match_neural N1a):
// the trainer is an external process, never linked, so PyTorch and CUDA stay
// out of this module and a missing trainer is a clear refusal.
//
// The orchestrator writes a work directory and runs
//
//     tools/train.sh tonematch --job <work>/job.json
//
// job.json (schema sonora.tonematch.job/1; paths relative to the job's folder):
//   {"schema", "mode": "capture|isolated|mix", "budget": "fast|best",
//    "good_enough": bool, "sample_rate": 48000, "baseline_score": float,
//    "reference": "reference.wav",        // the region, isolated, 48 kHz mono
//    "di": "di.wav",                      // the DI the baseline chain was fitted on
//    "teacher": "teacher.wav",            // that DI through the baseline chain
//    "pair_dry": "pair_dry.wav",          // capture only: aligned with `reference`
//    "holdout_fraction": 0.2,             // capture: the last part is never trained on
//    "out_dir": "out", "quick": bool}
//
// stdout: one progress line per sonora.tonematch.progress/1 (warm_start and
// fitting phases; baseline and verifying are the orchestrator's, other lines
// are dropped). SIGTERM is a cancel: keep the best checkpoint, write the
// result, exit. At exit the trainer writes <out_dir>/result.json:
//   {"schema": "sonora.tonematch.result/1", "stop": "done|good_enough|cancelled|budget",
//    "model": "model.nam", "eco": "eco.nam" (optional),
//    "architecture": "wavenet_feather|lstm", "base_model_id": "...",
//    "weights_use": "distributable|personal_non_commercial",
//    "training": { the ADR-0321 card `training` block }}
// A trainer that wrote no result.json (cancelled before a checkpoint, a
// crash) produced no model; the native chain stands.
//
// Offline only; allocates.
#pragma once

#include <atomic>
#include <string>

#include "sonora/analyze/tonematch_neural.h"
#include "sonora/json/json.h"

namespace sonora::analyze::neural {

constexpr const char* kJobSchema = "sonora.tonematch.job/1";
constexpr const char* kResultSchema = "sonora.tonematch.result/1";
constexpr const char* kJobFile = "job.json";
constexpr const char* kOutDir = "out";
constexpr const char* kResultFile = "result.json";

class ProgressSink {
public:
    virtual ~ProgressSink() = default;
    virtual void on_progress(const TrainerProgress& p) = 0;
};

class TrainerRunner {
public:
    virtual ~TrainerRunner() = default;
    // False with `why` when the trainer cannot be started (checked before
    // any analysis, so a missing trainer costs the operator nothing).
    virtual bool available(std::string& why) const = 0;
    // Runs the job in `job_file`, relays its progress lines to `sink`, and on
    // `cancel` asks it to stop and waits for it to write what it has. False
    // with `error` when it could not run or failed; the result file, if any,
    // is read by the caller.
    virtual bool run(const std::string& job_file, const std::atomic<bool>& cancel, ProgressSink& sink,
                     std::string& error) = 0;
};

struct TrainerResult {
    FitStop stop = FitStop::Done;
    std::string model_path;  // absolute
    std::string eco_path;    // absolute, empty when none
    sonora::tonematch::Architecture architecture = sonora::tonematch::Architecture::WaveNetFeather;
    std::string base_model_id;
    sonora::tonematch::LicenceLabel weights_use = sonora::tonematch::LicenceLabel::Distributable;
    json::Value training = json::Value::object();
};

// False with `error` (one sentence) when the file is malformed. `absent` is
// set when there is simply no result file (no model produced).
bool read_trainer_result(const std::string& out_dir, TrainerResult& out, bool& absent, std::string& error);

}  // namespace sonora::analyze::neural
