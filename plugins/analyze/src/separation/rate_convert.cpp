// SPDX-License-Identifier: GPL-3.0-or-later
#include "rate_convert.h"

#include <algorithm>

namespace sonora::analyze {
namespace {
constexpr std::uint32_t kBlock = 4096;
}

bool RateConverter::prepare(double file_rate, double model_rate, std::string& error) {
    plan_ = dsp::RatePlan{};
    // plan_rates(session, capture): the "session" is the file, the "capture"
    // rate is the model's.
    if (!dsp::plan_rates(file_rate, model_rate, &plan_, &error)) return false;
    if (!plan_.resample) return true;
    if (!dsp::prepare_pair(plan_, kBlock, &up_, &down_)) {
        error = "cannot prepare the rate converter";
        return false;
    }
    return true;
}

std::vector<float> RateConverter::run(dsp::Resampler& r, const float* in, std::size_t n, std::size_t max_in) {
    r.reset();
    std::vector<float> out;
    out.reserve(n * 2);
    std::vector<float> block(r.max_out() > 0 ? r.max_out() : 1u);
    for (std::size_t pos = 0; pos < n;) {
        const std::uint32_t take = static_cast<std::uint32_t>(std::min<std::size_t>(max_in, n - pos));
        const std::uint32_t got = r.process(in + pos, take, block.data(), static_cast<std::uint32_t>(block.size()));
        out.insert(out.end(), block.begin(), block.begin() + got);
        pos += take;
    }
    return out;
}

std::vector<float> RateConverter::to_model(const std::vector<float>& x) {
    return run(up_, x.data(), x.size(), kBlock);
}

std::vector<float> RateConverter::to_file(const std::vector<float>& y, std::size_t frames) {
    // prepare_pair sized `down_` for what one `up_` block makes, so that is
    // the largest block it may be fed.
    const std::vector<float> full = run(down_, y.data(), y.size(), up_.max_out());
    std::vector<float> out(frames, 0.0f);
    for (std::size_t i = 0; i < frames; ++i) {
        const std::size_t j = i + plan_.latency;
        if (j < full.size()) out[i] = full[j];
    }
    return out;
}

}  // namespace sonora::analyze
