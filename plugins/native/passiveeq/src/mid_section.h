// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second rack of the passive EQ (ADR-0390): a peak, a dip and a peak in
// the midrange, after the program network and before the iron. The response
// model draws the same specs, so what is drawn is what runs.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/rt.h"

namespace sonora::native::passiveeq {

constexpr int kMidSections = 3;  // low peak, dip, high peak

// Section `s` with its knob at `knob_db` (the dip's is positive and cuts).
dsp::FilterSpec mid_spec(int s, double freq_hz, double knob_db, double sample_rate) noexcept SONORA_RT;

// A frequency selector turned while audio runs glides to its new position on
// a log scale: a jump inside one 16-sample block put -44 dBFS of click above
// 5 kHz (the high boost, 3 to 16 kHz at +16 dB, 100 Hz tone at -6 dBFS,
// simulated from these equations); over 20 ms it is under -100.
class FreqGlide {
public:
    void prepare(double sample_rate) noexcept;
    void set(double hz, bool jump) noexcept SONORA_RT;
    double advance(std::uint32_t m) noexcept SONORA_RT;
    // The selector's own figure when still, not exp(log()) of it.
    double current() const noexcept;
    bool moving() const noexcept { return log_hz_.moving(); }

private:
    dsp::LinearSmoother log_hz_;
    double target_hz_ = 1000.0;
};

class MidSection {
public:
    using Values = std::array<double, kMidSections>;

    void prepare(double sample_rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;
    // Moves each section to these frequencies and knob values over m samples
    // (jump: at once). A section whose knob is at 0 is not run, so a session
    // without the rack renders bit for bit what it did.
    void retune(const Values& freq_hz, const Values& knob_db, std::uint32_t m, bool jump) noexcept SONORA_RT;
    // m samples in place of each channel, `stride` apart in `work`.
    void process(double* work, std::size_t stride, std::uint32_t channels, std::uint32_t m) noexcept SONORA_RT;

private:
    double rate_ = 48000.0;
    std::array<dsp::SvfRamp, kMidSections> ramp_;
    std::vector<std::array<dsp::SvfState, kMidSections>> state_;  // per channel
    Values freq_{}, knob_{};
    std::array<bool, kMidSections> active_{};
};

}  // namespace sonora::native::passiveeq
