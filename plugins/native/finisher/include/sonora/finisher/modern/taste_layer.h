// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern tonal stage's filter bank (plan finisher.role_rack S2b, C3):
// the high-pass and the twelve taste sections of tonal_profile.h, run on
// the Finisher core's output, before the parallel paths are summed and
// before the level match (A.9 rail 2: the level match counts the boosts).
//
// Every selectable design is turned into coefficients in prepare(), on the
// control thread, once per sample rate (matched designs, M. Vicanek,
// "Matched Second Order Digital Filters", 2016, dsp/biquad.h: no cramp near
// Nyquist, so a 9 kHz bell keeps its width). The audio thread only picks a
// precomputed row: nothing is designed, allocated or locked in process().
//
// A change of design (role, the recording entries, the engine) is a 20 ms
// per-sample ramp of every section's coefficients on the trapezoidal SVF
// (A. Simper, "Linear trap SVF", 2013): every intermediate is a stable
// filter and the state keeps its meaning, so the change has no click. A
// section that appears or disappears keeps its poles and ramps only its
// output mix, which is exactly a crossfade between the input and the
// section's output. A change asked mid-ramp waits for the ramp to end (at
// most 20 ms) instead of jumping from an intermediate.
//
// Zero latency (IIR). A bank with no section on and no ramp running does
// not touch the signal: Classic, and Modern without a role, stay
// bit-identical to the output before this stage existed.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/finisher/modern/tonal_profile.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr double kTonalRampMs = 20.0;

class TasteLayer {
public:
    static constexpr std::uint32_t kMaxChannels = 2;

    // Control thread. `designs[0]` should be the identity: the key the
    // caller uses for "no tonal stage". `ramp_ms` 0 switches at once (the
    // tests' click reference).
    bool prepare(const std::vector<TonalDesign>& designs, double sample_rate, std::uint32_t channels,
                 double ramp_ms = kTonalRampMs);

    // Lands on `key` at once and clears the state (prepare, a state restore).
    void snap(std::size_t key) noexcept SONORA_RT;
    // Ramps to `key` (out of range: the identity).
    void select(std::size_t key) noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    void reset() noexcept SONORA_RT;

    // No section on and nothing moving: process() is a no-op.
    bool idle() const noexcept;
    std::size_t key() const noexcept { return target_; }

private:
    struct Row {
        std::array<dsp::SvfCoeffs, kTonalSlots> c{};
        std::array<bool, kTonalSlots> on{};
    };
    void start(std::size_t key) noexcept SONORA_RT;
    bool moving() const noexcept;

    std::vector<Row> rows_;  // sized in prepare()
    std::array<dsp::SvfRamp, kTonalSlots> ramp_{};
    std::array<std::array<dsp::SvfState, kMaxChannels>, kTonalSlots> state_{};
    std::array<bool, kTonalSlots> live_{};  // section on, or ramping
    std::uint32_t channels_ = 0;
    std::uint32_t ramp_samples_ = 0;
    std::size_t target_ = 0;
    std::size_t pending_ = 0;
};

}  // namespace sonora::finisher::modern
