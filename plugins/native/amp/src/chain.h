// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the amp's audio thread runs for one capture: the network at its own
// rate, between the two resampler stages when the session is at another
// one (amp_resampler.h). Mono in, mono out. Built, prepared and timed on a
// control thread (build(), time_chain()); process() and reset() are
// real-time.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/native/amp_model.h"
#include "sonora/native/amp_timing_clock.h"
#include "sonora/dsp/resample.h"
#include "sonora/rt.h"

namespace sonora::native::amp {

class ModelChain {
public:
    // Not real-time. Prepares `model` for blocks of up to max_frames session
    // samples. False with *error set when the rates cannot be converted.
    bool build(std::unique_ptr<NeuralModel> model, double capture_rate, double session_rate,
               std::uint32_t max_frames, std::string* error);

    // Session samples, exact: the resampler pair's delay, or the network's
    // own when no conversion is needed.
    std::uint32_t latency() const noexcept { return latency_; }
    bool resampling() const noexcept { return plan_.resample; }
    std::uint32_t max_frames() const noexcept { return max_frames_; }

    // Not real-time. From here on the constant the network gives for silence
    // is taken off its output at the capture rate, and returned: the last
    // sample of four 128-sample blocks of zeros from the prewarmed state.
    // Ahead of the second resampler stage, so that silence is exact zeros
    // into it and exact zeros out at every rate. Leaves the chain reset.
    double remove_idle();

    void reset() noexcept SONORA_RT;
    // frames <= max_frames(). in and out may alias.
    void process(const float* in, float* out, std::uint32_t frames) noexcept SONORA_RT;

private:
    // reset()'s second half: the second stage's history filled with the
    // network's idle output (chain.cpp says why).
    void prime_down() noexcept SONORA_RT;
    // The network over `n` capture-rate samples, its idle output taken off.
    void run_model(const float* in, float* out, std::uint32_t n) noexcept SONORA_RT;

    std::unique_ptr<NeuralModel> model_;
    dsp::RatePlan plan_;
    dsp::Resampler up_, down_;
    std::vector<float> capture_;   // the network's block at the capture rate
    std::vector<float> fifo_;      // session-rate outputs not yet handed out
    std::uint32_t fill_ = 0;
    std::uint32_t latency_ = 0;
    std::uint32_t max_frames_ = 0;
    float idle_ = 0.0f;  // 0 unless remove_idle(); x - 0.0f is x
};

// The cost of a chain on this machine, ADR-0011 §3.5's way: per-block
// CPU time of the timing thread (amp_timing_clock.h says why not wall time;
// the wall clock only where there is no thread clock) of `blocks` blocks of `block` frames of a guitar-like
// test signal, the per-block minimum of `passes` runs, as p99.9 and max.
struct ChainCost {
    double p999_us = 0.0;
    double max_us = 0.0;
    // A run's total time was already over blocks x abort_max_us, so its
    // mean, and therefore its max, was over the bar: the timing stopped.
    bool stopped_early = false;
    // Timed on the thread's CPU clock; false: the wall-clock fallback.
    bool cpu_timed = false;
};
// Not real-time; leaves the chain reset.
ChainCost time_chain(ModelChain& chain, std::uint32_t block, int blocks, int passes, double abort_max_us,
                     TimingClock& clock);

}  // namespace sonora::native::amp
