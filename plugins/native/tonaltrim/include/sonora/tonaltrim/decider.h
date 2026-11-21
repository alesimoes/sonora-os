// SPDX-License-Identifier: GPL-3.0-or-later
//
// From band powers to band gains, once per hop (ADR-0333 §3):
// - tonal (slow): target shape minus the 3 s average shape;
// - peaks (fast): how far a band's short-time level stands over its
//   neighbours' trend and over its own slow average; cuts only;
// - combined by the Tonal/Peaks weight, dead zone with hysteresis, depth,
//   then ONE hard clamp to the range (never two separate 3 dB);
// - per-band attack/release smoothing, then the clamp again.
// Pure function of the band powers it was fed since reset(): no block size
// anywhere in it.
#pragma once

#include <array>
#include <cstdint>

#include "sonora/rt.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

class Decider {
public:
    // table: the analyzer's bands (kept by pointer, must outlive this).
    // range_cap_db: kMaxRangeDb, or kSideMaxRangeDb for the side channel.
    void prepare(const BandTable* table, double rate, std::uint32_t hop, std::uint32_t analysis_n,
                 double range_cap_db) noexcept;
    void reset() noexcept;
    // At a hop boundary only. p must be sanitized.
    void set_params(const Params& p) noexcept SONORA_RT;

    // power: kBands band mean squares of this hop's frame.
    void update(const double* power) noexcept SONORA_RT;

    // dB per band, within +/- the effective range. Exactly 0 when idle.
    const std::array<double, kBands>& gains() const noexcept { return gain_; }
    // The slow shape minus the target shape (dB): what is in excess (> 0)
    // or missing (< 0), before any dead zone or clamp. For telemetry.
    const std::array<double, kBands>& excess() const noexcept { return excess_; }
    // The peak detector's excess (dB over trend and slow average, before
    // its gate) and the gate's scatter unit per band (tests, telemetry).
    const std::array<double, kBands>& peak_excess() const noexcept { return peak_excess_; }
    double peak_sigma_db(std::uint32_t b) const noexcept { return peak_sigma_db_[b]; }
    // The clamped, unsmoothed target of the last hop (tests).
    const std::array<double, kBands>& targets() const noexcept { return target_; }

private:
    void band_shapes(const double* power, std::array<bool, kBands>& on) noexcept SONORA_RT;
    double peak_cut(std::uint32_t b, const std::array<bool, kBands>& on) noexcept SONORA_RT;
    void smooth_towards(const std::array<double, kBands>& t) noexcept SONORA_RT;

    const BandTable* table_ = nullptr;
    double rate_ = 48000.0;
    std::uint32_t hop_ = 128;
    double cap_db_ = kMaxRangeDb;
    double range_db_ = kMaxRangeDb;
    Params params_;
    double slow_alpha_ = 0.0;
    std::array<double, kBands> fast_alpha_{};
    std::array<double, kBands> peak_sigma_db_{};  // scatter of the fast level
    std::array<double, kBands> attack_alpha_{};
    std::array<double, kBands> release_alpha_{};
    std::array<bool, kBands> in_range_{};

    bool primed_ = false;
    std::array<double, kBands> slow_{};  // power / pink_ref, 3 s average
    std::array<double, kBands> fast_{};  // power / pink_ref, short average
    std::array<double, kBands> slow_shape_{};
    std::array<double, kBands> fast_shape_{};
    std::array<double, kBands> target_shape_{};
    std::array<bool, kBands> active_{};
    std::array<double, kBands> target_{};
    std::array<double, kBands> gain_{};
    std::array<double, kBands> excess_{};
    std::array<double, kBands> peak_excess_{};
};

}  // namespace sonora::tonaltrim
