// SPDX-License-Identifier: GPL-3.0-or-later
//
// One lane's resonance detector (ADR-0397 section 3): both channels together,
// the mid or the side. Per band: the power averaged over 30 ms; that average
// over a narrow triangle of bands (Sharpness) against the mean of the half
// octave around it, the triangle left out; what stands over Detect, through a
// 6 dB soft knee, times Depth, at most Max cut, is the wanted cut, which the
// attack and the release follow. A ratio of two levels of one signal: the
// same at any level.
//
// The surroundings are a mean of power, not of decibels: the harmonics of a
// voice then belong to each other's surroundings and only one that stands
// over its neighbours is cut, where a mean of decibels would see every
// harmonic stand over the gaps beside it.
#pragma once

#include <cstdint>
#include <vector>

#include "band_map.h"
#include "sonora/rt.h"

namespace sonora::native::resonance {

struct DetectorSettings {
    double half_width = 3.0;  // of the triangle, in bands
    double detect_db = 4.0;
    double depth = 0.7;       // 0 .. 1; 0 lets every cut go
    double max_cut_db = 9.0;
    double attack = 0.0;      // one-pole coefficients per frame
    double release = 0.0;
    double log2_low = 0.0, log2_high = 15.0;  // Hz
};

class Detector {
public:
    static constexpr double kMaxHalfWidth = 6.0;  // bands, a quarter octave each side
    static constexpr double kKneeDb = 6.0;

    // Allocates. average: the power average's coefficient per frame.
    // floor: the power per bin under which nothing is judged.
    void prepare(const BandMap& map, double average, double floor);
    void reset() noexcept SONORA_RT;

    // One frame, a few bands at a time: accept() for every band, then
    // sum(), then decide() for every band.
    void accept(std::uint32_t b, double power) noexcept SONORA_RT {
        env_[b] = average_ * env_[b] + (1.0 - average_) * power;
    }
    void sum(std::uint32_t from, std::uint32_t count) noexcept SONORA_RT;
    void decide(std::uint32_t b, const DetectorSettings& s) noexcept SONORA_RT;

    const std::vector<double>& cut_db() const noexcept { return cut_; }  // >= 0
    const std::vector<double>& gain() const noexcept { return gain_; }   // linear, <= 1

private:
    double wanted(std::uint32_t b, const DetectorSettings& s) const noexcept SONORA_RT;
    const BandMap* map_ = nullptr;
    double average_ = 0.0, floor_ = 0.0;
    std::vector<double> env_;     // averaged power per bin
    std::vector<double> prefix_;  // prefix_[b] = env_[0] + .. + env_[b - 1]
    std::vector<double> cut_, gain_;
};

}  // namespace sonora::native::resonance
