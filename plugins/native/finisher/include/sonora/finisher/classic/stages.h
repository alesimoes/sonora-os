// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's stages beyond the spectral decider. Each is a small state
// machine advanced once per decision (width, air), once per hop (balance) or
// per sample (dynamics); each is a pure function of what it was fed since
// reset(), so the whole processor stays block-size independent. None
// allocates after prepare().
#pragma once

#include <array>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/finisher/config.h"
#include "sonora/rt.h"

namespace sonora::finisher {

// 1 - exp(-interval / tau): a one-pole step for an update every `interval`
// samples.
double one_pole(double tau_s, double rate, double interval_samples) noexcept SONORA_RT;

// Per-band Side level against the Mid, steered to the profile's target.
// Feed-forward from the 3 s band powers of the INPUT's Mid and Side.
class WidthStage {
public:
    void prepare(const BandArray& centre_hz, double rate, std::uint32_t interval) noexcept;
    void reset() noexcept SONORA_RT;
    // pm, ps: this decision's Mid and Side band powers. silent: hold
    // everything (a pause must not let the image collapse and re-open).
    void update(const double* pm, const double* ps, const Params& p, bool silent) noexcept SONORA_RT;
    // dB added to the Side curve only, within +/- kMaxSideDb.
    const BandArray& offsets() const noexcept { return offset_; }
    // 10 log10 (sum Side / sum Mid) of the averages, -60 .. +12 dB.
    double width_db() const noexcept { return width_db_; }

private:
    BandArray centre_hz_{};
    BandArray pm_{}, ps_{};
    BandArray offset_{};
    double slow_alpha_ = 0.0, smooth_alpha_ = 0.0;
    double width_db_ = 0.0;
    bool primed_ = false;
};

// "Muffled": the high range sits under the mid range, relative to the
// target. What the spectral corrector's own lift leaves of that deficit is
// answered by a shelf from 4 kHz (full at 8 kHz), up to the profile's air.
class AirStage {
public:
    void prepare(const BandArray& centre_hz, double rate, std::uint32_t interval) noexcept;
    void reset() noexcept SONORA_RT;
    // excess: the decider's slow shape minus target; gains: what it applies.
    void update(const BandArray& excess, const BandArray& gains, const Params& p, bool silent) noexcept SONORA_RT;
    // The shelf's height now (dB, 0 .. kMaxAirDb) and its weight per band.
    double air_db() const noexcept { return air_; }
    double weight(std::uint32_t b) const noexcept { return weight_[b]; }
    // High range minus mid range re the target (dB): < 0 is muffled, > 0
    // bright. 0 when either range has under two bands inside the limits.
    double open_db() const noexcept { return open_db_; }

private:
    BandArray centre_hz_{};
    BandArray weight_{};
    double alpha_ = 0.0;
    double air_ = 0.0, open_db_ = 0.0;
};

// L/R balance from the 3 s powers of the input's two channels.
class BalanceStage {
public:
    void prepare(double rate, std::uint32_t hop) noexcept;
    void reset() noexcept SONORA_RT;
    // mean_l2, mean_r2: the hop's mean squares.
    void update(double mean_l2, double mean_r2, double amount) noexcept SONORA_RT;
    // Linear gains for the hop just decided; the caller ramps from the
    // previous hop's.
    double gain_l() const noexcept { return gain_l_; }
    double gain_r() const noexcept { return gain_r_; }
    // The input's imbalance (dB, L over R; > 0 leans left), before correction.
    double imbalance_db() const noexcept { return imbalance_db_; }
    // The correction in force (dB taken off the louder side's lead).
    double correction_db() const noexcept { return corr_db_; }

private:
    double slow_alpha_ = 0.0, smooth_alpha_ = 0.0;
    double pl_ = 0.0, pr_ = 0.0;
    double imbalance_db_ = 0.0, corr_db_ = 0.0;
    double gain_l_ = 1.0, gain_r_ = 1.0;
    bool primed_ = false;
};

// A soft-knee, channel-linked compressor whose threshold rides the
// programme's own 3 s level. Decided on a fixed 8-sample grid and ramped
// between, so the gain never depends on the host block.
class Dynamics {
public:
    static constexpr std::uint32_t kGrid = 8;
    static constexpr double kKneeDb = 6.0;
    // Glue role (ADR-0356 decision 10): the detector does not hear what a
    // 2nd-order high-pass at 80 Hz removes, so a bass note that the ear
    // hears as steady does not pump the whole programme; and it holds its
    // state under -60 dBFS (a mean power of 1e-6), where noise would be
    // learnt as programme.
    static constexpr double kSidechainHz = 80.0;
    static constexpr double kFreezePower = 1e-6;
    static constexpr std::uint32_t kMaxChannels = 8;

    // False (nothing prepared) for 0 channels or more than kMaxChannels: a
    // layout it cannot detect on is refused, not silently narrowed.
    bool prepare(double rate, std::uint32_t channels) noexcept;
    void reset() noexcept SONORA_RT;
    void set(const DynamicsSpec& spec, double amount) noexcept SONORA_RT;
    // In place, channel-major rows of n samples.
    void process(double* const* ch, std::uint32_t n) noexcept SONORA_RT;
    // The mean power under which the state is held. Classic keeps
    // kFreezePower; Modern raises it (FinisherCore::set_quiet_floor).
    void set_freeze_power(double power) noexcept SONORA_RT { freeze_power_ = power; }
    double freeze_power() const noexcept { return freeze_power_; }
    // Gain reduction now, dB >= 0; and the deepest since the last take.
    double reduction_db() const noexcept { return -g_db_; }
    double take_peak_reduction_db() noexcept SONORA_RT {
        const double p = peak_gr_;
        peak_gr_ = -g_db_;
        return p;
    }

private:
    void decide() noexcept SONORA_RT;

    double rate_ = 48000.0;
    std::uint32_t channels_ = 0;
    dsp::BiquadCoeffs hpf_;
    std::array<dsp::BiquadState, kMaxChannels> hpf_state_{};
    double env_alpha_ = 0.0, prog_alpha_ = 0.0;
    double attack_alpha_ = 0.0, release_alpha_ = 0.0;
    double threshold_db_ = 6.0, slope_ = 0.0, max_gr_db_ = 0.0;
    double env_ = 0.0, prog_ = 0.0;
    double g_db_ = 0.0;  // <= 0
    double lin_ = 1.0, lin_goal_ = 1.0, lin_step_ = 0.0;
    double peak_gr_ = 0.0;
    std::uint32_t tick_ = 0;
    std::uint32_t warm_ = 0;  // decisions taken on signal, for the running mean
    double freeze_power_ = kFreezePower;
};

}  // namespace sonora::finisher
