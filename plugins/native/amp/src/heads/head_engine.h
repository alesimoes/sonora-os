// SPDX-License-Identifier: GPL-3.0-or-later
//
// One head on the audio thread (ADR-0417): any HeadSpec, stereo kept stereo.
// It stands beside VoiceEngine and shares nothing with it but the gate and
// Tight (voice_input.h): the older voices are in saved mixes and must not
// move by a sample.
//
// What it owes its callers:
// - latency() is the oversampler's round trip: it depends on the quality and
//   the rate, never on a switch (a cascade head, cascade_amp.h, has its own,
//   one per rate). The circuit's own delay is its sound and is not reported.
// - The feedback loop has no delay in it: each sample solves the inverter and
//   the power stage as one, in at most kMaxLoopSteps steps of the inverter's
//   Newton iteration; a sample that does not agree by then takes the last
//   step and is counted.
// - While both inputs have been the same bits since reset(), one amplifier is
//   computed and its output copied: exact, and half the cost of a mono guitar
//   on a stereo track. When they part, the second channel starts from a copy
//   of the first one's state, which is the state it would have had.
// - Level: as VoiceEngine's calibration, a chord as loud as it came in with
//   the controls at noon, for the head and switches prepared.
#pragma once

#include <cstdint>
#include <memory>

#include "../voice_input.h"
#include "cascade_amp.h"
#include "heads.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/rt.h"

namespace sonora::native::amp {

enum class HeadQuality : std::uint32_t { Eco, Standard };  // 2x and 4x; half of it above 60 kHz

class HeadEngine {
public:
    static constexpr std::uint32_t kMaxChannels = VoiceInput::kMaxChannels;
    static constexpr std::uint32_t kChunk = 16;
    static constexpr std::uint32_t kMaxLoopSteps = dsp::CircuitCell::kMaxLoopIterations;

    HeadEngine();
    ~HeadEngine();

    // Not real-time. False when the head is not written or a circuit of it
    // cannot be solved; error() says which.
    bool prepare(const HeadSpec& spec, HeadQuality quality, double sample_rate, std::uint32_t channels);
    const char* error() const noexcept { return error_; }
    std::uint32_t latency() const noexcept;
    double level() const noexcept;

    // After a prepare() that returned true.
    void reset() noexcept SONORA_RT;
    // The next process() moves to these over its block; `jump` puts them
    // there at once.
    void set_knobs(const HeadKnobs& k, bool jump) noexcept SONORA_RT;
    // In place, frames <= kChunk.
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;

    // For tests and reports: samples dropped by a cell or the power stage,
    // samples whose loop did not agree, and the most steps one took.
    std::uint64_t restarts() const noexcept;
    std::uint64_t loop_misses() const noexcept;
    std::uint32_t max_loop_steps() const noexcept;

private:
    struct State;  // head_engine.cpp
    std::unique_ptr<State> s_;
    std::unique_ptr<CascadeAmp> c_;  // a cascade head plays; s_ is null
    const char* error_ = "";
};

}  // namespace sonora::native::amp
