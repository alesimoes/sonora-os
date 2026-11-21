// SPDX-License-Identifier: GPL-3.0-or-later
//
// Offline source separation (ADR-0328, plan ai.neural_models G2). A backend
// splits one file into named stems; which one ran is part of the answer, so
// every backend says whether it is the classical fallback or a model, and
// whether its weights are non-commercial. Offline only: it allocates and runs
// for seconds. Never reached from a `process`.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/mix_analysis.h"

namespace sonora::analyze {

// The label every report and window shows when a non_commercial model took
// part (plan §1.2 rule 2). One string so the UI and the reports agree.
inline constexpr const char* kNcModelLabel = "NC model";
// What a non_commercial model's card must say (plan §1.2 rule 1).
inline constexpr const char* kNcCardLabel = "personal / non-commercial use";
// The manifest `input.layout` this backend family understands: input tensor
// [1, 2, N] planar float32 at `input.sample_rate`, output [S, 2, N] or
// [1, S, 2, N] with S = `stems.size()` (ADR-0328 §3).
inline constexpr const char* kLayoutWaveformStems = "waveform_stems_v1";

struct SeparationInput {
    const float* interleaved = nullptr;  // frames x channels, not owned
    int channels = 0;                    // 1 or 2
    std::int64_t frames = 0;
    double sample_rate = 0.0;
};

struct SeparatedStem {
    std::string name;            // [a-z0-9_-]+, becomes a file name
    std::vector<float> samples;  // interleaved, same channels and frames as the input
};

struct SeparationOutput {
    int channels = 0;
    std::int64_t frames = 0;
    double sample_rate = 0.0;
    std::vector<SeparatedStem> stems;
};

class SeparationBackend {
public:
    virtual ~SeparationBackend() = default;
    // "model" or "hpss": the path the report names.
    virtual std::string path_id() const = 0;
    // The manifest name for a model, empty for the classical path.
    virtual std::string model_name() const = 0;
    virtual bool non_commercial() const = 0;
    virtual std::vector<std::string> stem_names() const = 0;
    // False with `error` on failure; "cancelled" when run.cancel went true.
    virtual bool separate(const SeparationInput& in, const RunOptions& run, SeparationOutput& out,
                          std::string& error) = 0;
};

}  // namespace sonora::analyze
