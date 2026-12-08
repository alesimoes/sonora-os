// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FIR applier's low guard (fir_applier.h, limit_low_boost): the realised
// response never rises above 0 dB from DC to zero_hz. Owner, 2026-12-08:
// the Finisher "adds 20, 30, up to about 60 Hz". Clamping the band gains is
// not enough: with a Hann-windowed frequency-sampling design (Oppenheim and
// Schafer, DTSP 3rd ed., section 7.5) the realised curve is the asked curve
// smoothed by the window's transform, whose main lobe is four design bins
// wide (190 Hz at 1024 taps, 750 Hz at 256), so a boost at 81-215 Hz
// reaches DC. The guard therefore checks what the design realises, at
// points every 10 Hz up to zero_hz (the response cannot move faster than a
// bin), and answers an overshoot with a cut on the design grid's points at
// or under zero_hz: the bass boost above stays, the leak under it is
// cancelled.
#include <algorithm>
#include <cmath>

#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/fir_applier.h"

namespace sonora::tonaltrim {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kCheckStepHz = 10.0;
constexpr int kTrimPasses = 6;
constexpr int kShrinks = 4;
}  // namespace

bool FirApplier::limit_low_boost(double zero_hz) {
    if (taps_ == 0 || !(zero_hz > 0.0)) return false;
    const double bin_hz = rate_ / taps_;
    low_bins_ = static_cast<std::uint32_t>(std::floor(zero_hz / bin_hz)) + 1;
    low_checks_ = static_cast<std::uint32_t>(std::floor(zero_hz / kCheckStepHz)) + 1;
    // The fallback lowers only the bands whose leak can reach zero_hz: the
    // main lobe's half width is two bins.
    shrink_below_hz_ = zero_hz + 4.0 * bin_hz;
    low_cos_.assign(static_cast<std::size_t>(low_checks_) * taps_, 0.0);
    low_sin_.assign(static_cast<std::size_t>(low_checks_) * taps_, 0.0);
    for (std::uint32_t c = 0; c < low_checks_; ++c) {
        const double w = 2.0 * kPi * std::min(c * kCheckStepHz, zero_hz) / rate_;
        for (std::uint32_t m = 0; m < taps_; ++m) {
            low_cos_[c * taps_ + m] = std::cos(w * m);
            low_sin_[c * taps_ + m] = std::sin(w * m);
        }
    }
    return true;
}

double FirApplier::low_overshoot_db() const noexcept SONORA_RT {
    // padded_[0 .. taps) holds the design just made (design_once).
    double worst2 = 0.0;
    for (std::uint32_t c = 0; c < low_checks_; ++c) {
        const double* cs = low_cos_.data() + static_cast<std::size_t>(c) * taps_;
        const double* sn = low_sin_.data() + static_cast<std::size_t>(c) * taps_;
        double re = 0.0, im = 0.0;
        for (std::uint32_t m = 0; m < taps_; ++m) {
            re += padded_[m] * cs[m];
            im += padded_[m] * sn[m];
        }
        worst2 = std::max(worst2, re * re + im * im);
    }
    return 10.0 * std::log10(worst2 + 1e-300);
}

void FirApplier::design_guarded(std::array<double, kBands>& db, std::complex<double>* out) noexcept SONORA_RT {
    design_once(db, out);
    if (low_checks_ == 0) return;
    const auto centres = band_centres();
    for (int shrink = 0; shrink <= kShrinks; ++shrink) {
        for (int pass = 0; pass < kTrimPasses; ++pass) {
            const double over = low_overshoot_db();
            if (over <= kLowGuardTolDb) return;
            // Twice the overshoot: a grid point moves the realised response
            // at most fully, usually about half (it sits between points).
            for (std::uint32_t k = 0; k < low_bins_; ++k) trim_db_[k] -= 2.0 * over;
            design_once(db, out);
        }
        if (low_overshoot_db() <= kLowGuardTolDb) return;
        // Trimming is held at the curve's floor (design()): the boosts that
        // leak are lowered instead, halved per round, the last round to 0.
        for (std::uint32_t b = 0; b < kBands; ++b)
            if (db[b] > 0.0 && centres[b] < shrink_below_hz_) db[b] = shrink == kShrinks - 1 ? 0.0 : 0.5 * db[b];
        std::fill(trim_db_.begin(), trim_db_.end(), 0.0);
        design_once(db, out);
    }
}

}  // namespace sonora::tonaltrim
