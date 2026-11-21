// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/core.h"

#include <algorithm>

#include "sonora/dsp/denormals.h"

namespace sonora::tonaltrim {

bool TonalTrimCore::prepare(double rate, std::uint32_t channels, Quality quality) {
    if (channels < 1 || channels > 2 || !make_geometry(rate, quality, geo_)) return false;
    if (!analyzer_.prepare(rate, geo_.analysis_n)) return false;
    if (!fir_.prepare(rate, geo_.fir_taps, geo_.conv_n, geo_.hop)) return false;
    channels_ = channels;
    deciders_[0].prepare(&analyzer_.bands(), rate, geo_.hop, geo_.analysis_n, kMaxRangeDb);
    deciders_[1].prepare(&analyzer_.bands(), rate, geo_.hop, geo_.analysis_n, kSideMaxRangeDb);
    sched_.prepare(channels, geo_.hop);
    hist_.assign(static_cast<std::size_t>(channels) * geo_.history, 0.0);
    scratch_.assign(static_cast<std::size_t>(channels) * geo_.hop, 0.0);
    params_ = sanitize(params_);
    pending_ = params_;
    has_pending_ = true;
    reset();
    return true;
}

void TonalTrimCore::reset() noexcept SONORA_RT {
    sched_.reset();
    fir_.reset();
    for (Decider& d : deciders_) d.reset();
    std::fill(hist_.begin(), hist_.end(), 0.0);
    hops_ = 0;
}

void TonalTrimCore::set_params(const Params& p) noexcept SONORA_RT {
    pending_ = sanitize(p);
    has_pending_ = true;
}

void TonalTrimCore::process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT {
    const dsp::DenormalGuard guard;
    sched_.process(in, out, frames, [this]() noexcept { run_hop(); });
}

void TonalTrimCore::take_params() noexcept SONORA_RT {
    if (!has_pending_) return;
    has_pending_ = false;
    const bool ms = channels_ == 2 && pending_.mid_side;
    if (ms != mid_side_) {
        // Re-express the kept history in the new basis (L,R <-> M,S) so the
        // FIR's overlap stays continuous, and start both deciders afresh:
        // a deterministic switch at this hop, whatever the host block.
        double* a = history(0);
        double* b = history(1);
        for (std::uint32_t i = 0; i < geo_.history; ++i) {
            const double x = a[i], y = b[i];
            a[i] = ms ? 0.5 * (x + y) : x + y;
            b[i] = ms ? 0.5 * (x - y) : x - y;
        }
        for (Decider& d : deciders_) d.reset();
        mid_side_ = ms;
    }
    params_ = pending_;
    for (Decider& d : deciders_) d.set_params(params_);
}

void TonalTrimCore::push_history() noexcept SONORA_RT {
    const std::uint32_t keep = geo_.history - geo_.hop;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        double* h = history(c);
        std::copy(h + geo_.hop, h + geo_.history, h);
        std::copy(sched_.hop_in(c), sched_.hop_in(c) + geo_.hop, h + keep);
    }
    if (mid_side_) {
        double* m = history(0) + keep;
        double* s = history(1) + keep;
        for (std::uint32_t i = 0; i < geo_.hop; ++i) {
            const double l = m[i], r = s[i];
            m[i] = 0.5 * (l + r);
            s[i] = 0.5 * (l - r);
        }
    }
}

void TonalTrimCore::analyse_and_decide() noexcept SONORA_RT {
    const std::uint32_t frame_at = geo_.history - geo_.analysis_n;
    if (mid_side_) {
        for (std::uint32_t c = 0; c < 2; ++c) {
            analyzer_.band_powers(history(c) + frame_at, power_[c].data());
            deciders_[c].update(power_[c].data());
            fir_.set_gains(c, deciders_[c].gains());
        }
        return;
    }
    // Linked: one curve from the pair's energy (mean of the L and R band
    // powers), the same filter on both, so the image never moves and L-R
    // is never created (plan §5). Not the per-frame maximum the plan named:
    // the max of two noisy estimates is biased up by as much as 1.7 dB in
    // the one-bin bands (measured on independent pink L/R), which read as a
    // permanent 30 Hz excess (ADR-0333 §4).
    analyzer_.band_powers(history(0) + frame_at, power_[0].data());
    if (channels_ == 2) {
        analyzer_.band_powers(history(1) + frame_at, power_[1].data());
        for (std::uint32_t b = 0; b < kBands; ++b) power_[0][b] = 0.5 * (power_[0][b] + power_[1][b]);
    }
    deciders_[0].update(power_[0].data());
    fir_.set_gains(0, deciders_[0].gains());
}

void TonalTrimCore::apply_filters() noexcept SONORA_RT {
    const std::uint32_t seg_at = geo_.history - geo_.lookahead - geo_.conv_n;
    for (std::uint32_t c = 0; c < channels_; ++c)
        fir_.apply(mid_side_ ? c : 0, history(c) + seg_at, scratch_.data() + c * geo_.hop);
    fir_.commit();
    if (mid_side_) {
        double* m = scratch_.data();
        double* s = scratch_.data() + geo_.hop;
        for (std::uint32_t i = 0; i < geo_.hop; ++i) {
            const double mi = m[i], si = s[i];
            m[i] = mi + si;
            s[i] = mi - si;
        }
    }
    for (std::uint32_t c = 0; c < channels_; ++c)
        std::copy(scratch_.data() + c * geo_.hop, scratch_.data() + (c + 1) * geo_.hop, sched_.hop_out(c));
}

void TonalTrimCore::run_hop() noexcept SONORA_RT {
    take_params();
    push_history();
    analyse_and_decide();
    apply_filters();
    ++hops_;
}

}  // namespace sonora::tonaltrim
