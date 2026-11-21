// SPDX-License-Identifier: GPL-3.0-or-later
//
// Offline whole-buffer rate conversion for the separation model (ADR-0328):
// file rate -> model rate and back, on common/dsp's polyphase pair (ADR-0180).
// The pair's latency is exact and known (RatePlan::latency, in file samples),
// so the round trip is compensated by dropping that many leading samples.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/dsp/resample.h"

namespace sonora::analyze {

class RateConverter {
public:
    // False with `error` when the rates are not plannable (plan_rates).
    bool prepare(double file_rate, double model_rate, std::string& error);
    bool needed() const noexcept { return plan_.resample; }
    // Zeros to append to a file-rate buffer so its tail survives the filter
    // delay of both stages.
    std::size_t tail_pad() const noexcept { return needed() ? plan_.latency + 64u : 0u; }

    // file rate -> model rate; `x` should already carry tail_pad() zeros.
    std::vector<float> to_model(const std::vector<float>& x);
    // model rate -> file rate; the result has exactly `frames` samples, the
    // round-trip latency removed.
    std::vector<float> to_file(const std::vector<float>& y, std::size_t frames);

private:
    static std::vector<float> run(dsp::Resampler& r, const float* in, std::size_t n, std::size_t max_in);
    dsp::RatePlan plan_;
    dsp::Resampler up_, down_;
};

}  // namespace sonora::analyze
