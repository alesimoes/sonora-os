// SPDX-License-Identifier: GPL-3.0-or-later
//
// The linear half of AS Console EQ: the high pass and three bands, their
// selector glides and their OFF fades. It holds no parameter: the processor
// hands it the settings of each control block.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sections.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/rt.h"

namespace sonora::native::console_eq {

// A selector turned while audio runs glides on a log scale over 20 ms: a jump
// of a corner inside one control block is heard as a click.
class Glide {
public:
    void prepare(double sample_rate) noexcept;
    void set(double hz, bool jump) noexcept SONORA_RT;
    double advance(std::uint32_t m) noexcept SONORA_RT;
    bool moving() const noexcept { return log_hz_.moving(); }

private:
    dsp::LinearSmoother log_hz_;
};

enum Selector : int { kSelHp = 0, kSelLow, kSelMid, kSelHigh, kSelectorCount };

class EqChain {
public:
    void prepare(double sample_rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;
    // The position of one selector in Hz; 0: OFF. `jump`: at once.
    void select(int selector, double hz, bool jump) noexcept SONORA_RT;
    // True while a glide or a fade is running.
    bool moving() const noexcept;
    // Moves the sections to these settings over m samples (jump: at once).
    // The *_hz fields are ignored: the glides supply them. True while a
    // section has yet to close, so it wants one more call.
    bool retune(const Settings& s, std::uint32_t m, bool jump) noexcept SONORA_RT;
    // m samples in place of each channel, `stride` apart in `work`.
    void process(double* work, std::size_t stride, std::uint32_t channels, std::uint32_t m) noexcept SONORA_RT;

private:
    double rate_ = 48000.0;
    std::array<Glide, kSelectorCount> glide_;
    // 0 out of circuit, 1 in: a section switched OFF fades, it does not jump.
    std::array<dsp::LinearSmoother, kSelectorCount> engage_;
    std::array<dsp::SvfRamp, kSectionCount> ramp_;
    std::vector<std::array<dsp::SvfState, kSectionCount>> state_;  // per channel
    std::array<bool, kSectionCount> active_{}, closing_{};
    // The high pass cannot fade by its gain, so it crossfades with its input.
    double hp_from_ = 0.0, hp_to_ = 0.0;
};

}  // namespace sonora::native::console_eq
