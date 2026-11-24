// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ONNX predictor of the tone search's warm start (ADR-0310 §4, ADR-0066):
// a `param_mlp_v1` model reads the reference's feature vector and answers
// the normalised parameters of the profile's searchable rows followed by one
// log-sigma per row. The graph holds its own input normalisation (training/
// predictor/schema.md), so the C++ side sends the raw feature vector.
//
// It runs through the manifest's ModelRunner, so a build without ONNX Runtime
// gets the stub runner's refusal and the search runs unchanged; nothing here
// links ONNX Runtime itself. It refuses what it cannot trust: a layout other
// than param_mlp_v1, a file over 1.5 MB, a digest that differs from the
// manifest's (verify_file), an output of the wrong size or a non-finite one.
// One query is timed; over 20 ms the head is not used and the report says so.
// Offline only; allocates. Never from the audio thread.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "model_loader.h"
#include "sonora/analyze/param_predictor.h"
#include "sonora/analyze/warm_start_report.h"

namespace sonora::analyze {

inline constexpr const char* kParamMlpLayout = "param_mlp_v1";
// ADR-0310 §4: 50-300 k parameters, small enough to ship; the digest check
// would also catch a swapped file, this catches an honest but wrong one.
inline constexpr std::int64_t kMaxParamModelBytes = 1500000;
inline constexpr double kMaxQueryMs = 20.0;

// The manifest name `--warm-start auto` looks for: one model per head.
inline std::string predictor_model_name(PredictorHead head) {
    return std::string("param_predictor_") + predictor_head_name(head);
}

class OrtParamPredictor final : public ParamPredictor, public QueryTimed {
public:
    // Milliseconds from a monotonic clock; injected so a test needs no wait.
    using ClockMs = std::function<double()>;

    // `base_seed` is the command's static seed: the prediction is that chain
    // with the searched parameters set to the model's answer.
    OrtParamPredictor(std::unique_ptr<ModelRunner> runner, std::string model_id, InstrumentProfile profile,
                      ChainProposal base_seed, ClockMs clock = {});

    bool predict(const PredictorInput& input, WarmStart& out, std::string& error) override;
    double last_query_ms() const override { return last_ms_; }

private:
    std::unique_ptr<ModelRunner> runner_;
    std::string model_id_;
    InstrumentProfile profile_;
    ChainProposal base_seed_;
    ClockMs clock_;
    double last_ms_ = -1.0;
};

// Null with `error` when `name` cannot be trusted or run: not in the manifest,
// a layout other than param_mlp_v1, over kMaxParamModelBytes (declared or on
// disk), policy, size or sha256 mismatch, or no ONNX Runtime in this build.
std::unique_ptr<OrtParamPredictor> load_param_predictor(const Manifest& manifest, std::string_view name,
                                                        const std::string& models_dir, const ModelPolicy& policy,
                                                        RunnerFactory& factory, const InstrumentProfile& profile,
                                                        const ChainProposal& base_seed, std::string& error,
                                                        OrtParamPredictor::ClockMs clock = {});

}  // namespace sonora::analyze
