// SPDX-License-Identifier: GPL-3.0-or-later
#include "sub_tracker.h"

#include <cmath>

namespace sonora::native {

namespace {
constexpr double kHysteresis = 0.25;
constexpr double kJitter = 0.04;     // agreeing periods differ by less
constexpr double kOctaveHold = 0.03;  // seconds an octave jump must persist
constexpr double kPeakTau = 0.03;
// The range bounds, widened so a note at the band's edge still locks.
constexpr double kLoSlack = 0.85, kHiSlack = 1.15;
}  // namespace

void SubTracker::prepare(double sample_rate, double lo_hz, double hi_hz) noexcept {
    fs_ = sample_rate;
    // Sub period = 2 band periods.
    min_period_ = 2.0 * fs_ / (hi_hz * kHiSlack);
    max_period_ = 2.0 * fs_ / (lo_hz * kLoSlack);
    decay_ = std::exp(-1.0 / (kPeakTau * fs_));
    reset();
}

void SubTracker::reset() noexcept {
    prev_ = run_pk_ = pk_ = pk_prev_ = amp_ = 0.0;
    t0_ = t1_ = t2_ = 0.0;
    period_ = pending_ = sus_ = age_ = 0.0;
    n_ = 0.0;
    count_ = parity_ = lock_parity_ = 0;
    armed_ = locked_ = lock_event_ = false;
}

void SubTracker::process(double b) noexcept {
    n_ += 1.0;
    lock_event_ = false;
    const double a = std::fabs(b);
    if (a > pk_) pk_ = a;
    run_pk_ = a > run_pk_ * decay_ ? a : run_pk_ * decay_;
    if (run_pk_ < 1e-30) run_pk_ = 0.0;

    if (!active()) {
        armed_ = false;
    } else {
        const double h = kHysteresis * run_pk_;
        if (b <= -h) armed_ = true;
        if (armed_ && prev_ <= 0.0 && b > 0.0) {
            armed_ = false;
            const double frac = -prev_ / (b - prev_);
            on_crossing(n_ - 1.0 + frac);
        }
    }
    prev_ = b;
    // No crossing for 1.5 sub periods: the note is gone.
    if (locked_ && n_ - t0_ > 1.5 * period_) {
        locked_ = false;
        count_ = 0;
        pending_ = 0.0;
        sus_ = 0.0;
    }
}

void SubTracker::on_crossing(double t) noexcept {
    const double span = t - t0_;
    amp_ = pk_ > pk_prev_ ? pk_ : pk_prev_;
    pk_prev_ = pk_;
    pk_ = 0.0;
    t2_ = t1_;
    t1_ = t0_;
    t0_ = t;
    ++parity_;
    if (count_ < 3) ++count_;
    // A long gap restarts the count: the periods before it say nothing.
    if (span > max_period_) count_ = 1;
    if (count_ < 3) return;
    accept_period(t0_ - t2_, span);
    if (locked_ && (parity_ & 1u) == lock_parity_) {
        lock_event_ = true;
        age_ = n_ - t0_;
    }
}

void SubTracker::accept_period(double t2, double span) noexcept {
    if (t2 < min_period_ || t2 > max_period_) return;
    const bool close = std::fabs(t2 / (locked_ ? period_ : pending_ > 0.0 ? pending_ : t2) - 1.0) < kJitter;
    if (!locked_) {
        if (pending_ > 0.0 && close) {
            period_ = 0.5 * (t2 + pending_);
            locked_ = true;
            lock_parity_ = parity_ & 1u;
            pending_ = 0.0;
            sus_ = 0.0;
        } else {
            pending_ = t2;
        }
        return;
    }
    if (close) {
        period_ += 0.3 * (t2 - period_);
        sus_ = 0.0;
        return;
    }
    const double r = t2 / period_;
    const bool octave = std::fabs(r - 2.0) < 0.2 || std::fabs(r - 0.5) < 0.1;
    if (octave) {
        sus_ += span;
        if (sus_ < kOctaveHold * fs_) return;
    }
    // A new note: two agreeing periods, then follow it.
    if (pending_ > 0.0 && std::fabs(t2 / pending_ - 1.0) < kJitter) {
        period_ = t2;
        pending_ = 0.0;
        sus_ = 0.0;
    } else {
        pending_ = t2;
    }
}

}  // namespace sonora::native
