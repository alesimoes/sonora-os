// SPDX-License-Identifier: GPL-3.0-or-later
//
// A miked cabinet as the last stage of another processor (ADR-0417 section 9):
// miked_response() of cab_model.h, brought to the session's rate and convolved.
// AS Amp owns one behind its heads. AS Cab does not use it: it also plays files
// and hands responses over while running, which this never does.
//
// One response from prepare() to the next. Latency 0: the convolver's, and the
// response is minimum phase.
#pragma once

#include <cstdint>
#include <memory>

#include "cab_model.h"
#include "sonora/rt.h"

namespace sonora::native::cab {

class CabStage {
public:
    static constexpr std::uint32_t kMaxChannels = 2;

    CabStage();
    ~CabStage();

    // Not real-time. False when the setup has no response or the rate cannot be
    // reached from kBuiltinRate; error() says which. The response is scaled by
    // kBuiltinRate / sample_rate, as AS Cab's (its level is the model's).
    // Computing one takes about 0.1 s (estimated), and every switch of a head is
    // a prepare(): the same setup, rate and channels again keep the response
    // and only reset.
    bool prepare(const CabSetup& setup, double sample_rate, std::uint32_t channels);
    const char* error() const noexcept { return error_; }

    // After a prepare() that returned true.
    void reset() noexcept SONORA_RT;
    // In place, any number of frames.
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;

private:
    struct State;  // cab_stage.cpp
    std::unique_ptr<State> s_;
    const char* error_ = "";
};

}  // namespace sonora::native::cab
