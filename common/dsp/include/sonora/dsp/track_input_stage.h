// SPDX-License-Identifier: GPL-3.0-or-later
//
// The top of a track strip (ADR-0387): the input trim and the phase
// (polarity) switch as one signed gain, before the strip filters and the
// inserts. Neutral DSP (ADR-0008 §1), no latency.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::dsp {

struct TrackInputParams {
    float trim_db = 0.0f;
    bool invert = false;
    bool operator==(const TrackInputParams& o) const {
        return trim_db == o.trim_db && invert == o.invert;
    }
};

// Steps of 0.05 dB, 11 signed bits, and the switch above them: the twelve
// bits pack_track_filters() leaves free, so the strip's top reaches the
// audio thread as the one word it already reads. 0 is unity, not inverted.
inline constexpr int kTrackInputShift = 52;
std::uint64_t pack_track_input(const TrackInputParams& p) noexcept;
TrackInputParams unpack_track_input(std::uint64_t word) noexcept SONORA_RT;

class TrackInputStage {
public:
    static constexpr double kFadeSeconds = 0.010;

    explicit TrackInputStage(double sample_rate = 48000.0) noexcept;
    // Not on the audio thread: snaps to the target.
    void set_sample_rate(double sample_rate) noexcept;
    // The stage's bits of a strip word; the filters' are ignored.
    void set_word(std::uint64_t word) noexcept SONORA_RT;
    // Jumps to the target: a fresh render, or another track on this row.
    void snap() noexcept SONORA_RT;
    // In place. A new gain is a straight ramp over kFadeSeconds, through
    // zero for a flip, so neither clicks; at unity the planes are not
    // touched. The ramp counts samples, so the output does not depend on
    // how the host cuts its blocks.
    void process(float* const* planes, int channels, std::uint32_t n) noexcept SONORA_RT;

private:
    double rate_ = 48000.0;
    std::uint64_t bits_ = 0;
    double from_ = 1.0;
    double goal_ = 1.0;
    std::uint32_t length_ = 1;   // samples in a ramp
    std::uint32_t left_ = 0;     // samples of the running ramp still to play
};

}  // namespace sonora::dsp
