// SPDX-License-Identifier: GPL-3.0-or-later
//
// Period tracker for AS Sub: rising zero crossings of the band-limited
// signal, interpolated linearly between samples, armed by a Schmitt
// hysteresis of a quarter of the running peak so noise near zero cannot
// re-trigger. The period reported is the SUB period: the distance between
// crossings two apart. A band holding 2f and 3f of a missing f has crossings
// unevenly spaced, but every second one is exactly 1/f apart, so the sub is
// jitter-free where a single-crossing period would not be.
//
// An octave jump (2x or 1/2x of the locked period) is accepted only after it
// has persisted 30 ms; any other jump needs two agreeing periods.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::native {

class SubTracker {
public:
    void prepare(double sample_rate, double lo_hz, double hi_hz) noexcept;
    void reset() noexcept;
    // One band-limited sample. After it, lock_event() says whether this
    // sample carried a phase-lock crossing.
    void process(double band) noexcept SONORA_RT;

    bool locked() const noexcept { return locked_; }
    // The running peak is above the gate (-70 dBFS of band amplitude).
    bool active() const noexcept { return run_pk_ > kGateAmp; }
    bool lock_event() const noexcept { return lock_event_; }
    // Samples since the crossing of the event (0 < age <= 1).
    double crossing_age() const noexcept { return age_; }
    // Sub period in samples (two band periods), valid when locked().
    double sub_period() const noexcept { return period_; }
    double band_hz() const noexcept { return locked_ ? 2.0 * fs_ / period_ : 0.0; }
    // Peak of the last full crossing span, the band's amplitude.
    double amplitude() const noexcept { return amp_; }

    static constexpr double kGateAmp = 3.1622776601683795e-4;  // -70 dBFS

private:
    void on_crossing(double t) noexcept;
    void accept_period(double t2, double span) noexcept;

    double fs_ = 48000.0;
    double min_period_ = 0.0, max_period_ = 0.0;
    double decay_ = 0.0;
    double prev_ = 0.0, run_pk_ = 0.0, pk_ = 0.0, pk_prev_ = 0.0, amp_ = 0.0;
    double t0_ = 0.0, t1_ = 0.0, t2_ = 0.0;
    double period_ = 0.0, pending_ = 0.0, sus_ = 0.0, age_ = 0.0;
    double n_ = 0.0;
    std::uint32_t count_ = 0, parity_ = 0, lock_parity_ = 0;
    bool armed_ = false, locked_ = false, lock_event_ = false;
};

}  // namespace sonora::native
