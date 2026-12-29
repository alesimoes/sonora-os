// SPDX-License-Identifier: GPL-3.0-or-later
//
// The computed cabinet of AS Cab without its loader (cab.cpp): the same
// response, rate conversion, level and convolver, so the two agree sample for
// sample (tests/test_cab_stage.cpp).
#include "cab_stage.h"

#include <cmath>
#include <vector>

#include "cab_resample.h"
#include "sonora/dsp/convolver.h"
#include "sonora/native/cab.h"

namespace sonora::native::cab {

namespace {

// AS Cab's, so the cost and the rounding are its own.
constexpr std::uint32_t kStagePartition = 128;

bool same_setup(const CabSetup& a, const CabSetup& b) noexcept {
    return a.cabinet == b.cabinet && a.speaker == b.speaker && a.mic == b.mic && a.position == b.position &&
           a.distance_cm == b.distance_cm && a.mic_on == b.mic_on;
}

}  // namespace

struct CabStage::State {
    CabSetup setup;
    double sample_rate = 0.0;
    std::uint32_t channels = 0;
    dsp::ConvolutionKernel kernel;
    dsp::Convolver conv[kMaxChannels];

    bool build(const std::vector<double>& taps) {
        const auto n = static_cast<std::uint32_t>(taps.size());
        if (!kernel.prepare(kStagePartition, n) || !kernel.set(taps.data(), n)) return false;
        for (std::uint32_t c = 0; c < channels; ++c) {
            if (!conv[c].prepare(kStagePartition, n)) return false;
        }
        return true;
    }
};

CabStage::CabStage() = default;
CabStage::~CabStage() = default;

bool CabStage::prepare(const CabSetup& setup, double sample_rate, std::uint32_t channels) {
    error_ = "";
    if (s_ && s_->sample_rate == sample_rate && s_->channels == channels && same_setup(s_->setup, setup)) {
        reset();
        return true;
    }
    // A refusal leaves no stage: the old response belongs to another setup.
    s_.reset();
    if (channels == 0 || channels > kMaxChannels) {
        error_ = "the cabinet plays one or two channels";
        return false;
    }
    if (!(sample_rate >= 1000.0 && sample_rate <= 768000.0)) {
        error_ = "the cabinet cannot run at this sample rate";
        return false;
    }
    const std::vector<float> h = miked_response(setup);
    if (h.empty()) {
        error_ = "there is no response for this cabinet, speaker and microphone";
        return false;
    }
    std::vector<double> taps;
    if (!resample(h.data(), h.size(), kBuiltinRate, sample_rate, taps)) {
        error_ = "the cabinet cannot be converted to this sample rate";
        return false;
    }
    // The resampler keeps sample values, so the sum follows the rate
    // (CabImpl::builtin_gain).
    const double gain = kBuiltinRate / sample_rate;
    if (gain != 1.0) {
        for (double& tap : taps) tap *= gain;
    }
    auto next = std::make_unique<State>();
    next->setup = setup;
    next->sample_rate = sample_rate;
    next->channels = channels;
    if (!next->build(taps)) {
        error_ = "the cabinet's response could not be prepared";
        return false;
    }
    s_ = std::move(next);
    return true;
}

void CabStage::reset() noexcept SONORA_RT {
    if (!s_) return;
    for (std::uint32_t c = 0; c < s_->channels; ++c) s_->conv[c].reset();
}

void CabStage::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    if (!s_) return;
    for (std::uint32_t c = 0; c < s_->channels; ++c) s_->conv[c].process(s_->kernel, io[c], io[c], frames);
}

}  // namespace sonora::native::cab
