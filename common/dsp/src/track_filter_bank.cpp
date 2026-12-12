// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/track_filter_bank.h"

#include <algorithm>
#include <cmath>

namespace sonora::dsp {

namespace {

constexpr std::uint64_t kFreqMask = (std::uint64_t{1} << 24) - 1;
constexpr double kFreqScale = 100.0;
constexpr std::uint64_t kHpOn = std::uint64_t{1} << 48;
constexpr std::uint64_t kHpSteep = std::uint64_t{1} << 49;
constexpr std::uint64_t kLpOn = std::uint64_t{1} << 50;
constexpr std::uint64_t kLpSteep = std::uint64_t{1} << 51;
// Closer than this in log Hz (0.001 %) the glide lands on the target.
constexpr double kLandLog = 1e-5;

std::uint64_t freq_bits(float hz) {
    // Clamped before the cast: a float beyond the field, or NaN, must not
    // reach a conversion that is undefined for it.
    const double max = static_cast<double>(kFreqMask);
    const double h = std::isfinite(hz) ? static_cast<double>(hz) * kFreqScale : 0.0;
    return static_cast<std::uint64_t>(std::round(std::min(max, std::max(0.0, h))));
}

}  // namespace

std::uint64_t pack_track_filters(const TrackFilterParams& p) noexcept {
    std::uint64_t w = freq_bits(p.hp_hz) | (freq_bits(p.lp_hz) << 24);
    if (p.hp_on) w |= kHpOn;
    if (p.hp_steep) w |= kHpSteep;
    if (p.lp_on) w |= kLpOn;
    if (p.lp_steep) w |= kLpSteep;
    return w;
}

TrackFilterParams unpack_track_filters(std::uint64_t w) noexcept SONORA_RT {
    TrackFilterParams p;
    p.hp_hz = static_cast<float>(static_cast<double>(w & kFreqMask) / kFreqScale);
    p.lp_hz = static_cast<float>(static_cast<double>((w >> 24) & kFreqMask) / kFreqScale);
    p.hp_on = (w & kHpOn) != 0;
    p.hp_steep = (w & kHpSteep) != 0;
    p.lp_on = (w & kLpOn) != 0;
    p.lp_steep = (w & kLpSteep) != 0;
    return p;
}

TrackFilterBank::TrackFilterBank(double sample_rate) noexcept {
    hp_.high = true;
    lp_.high = false;
    set_sample_rate(sample_rate);
}

void TrackFilterBank::set_sample_rate(double sample_rate) noexcept {
    rate_ = sample_rate > 0.0 ? sample_rate : 48000.0;
    fade_step_ = 1.0 / std::max(1.0, kFadeSeconds * rate_);
    glide_ = 1.0 - std::exp(-static_cast<double>(kSubBlock) / (kGlideSeconds * rate_));
    snap();
}

void TrackFilterBank::set_target(const TrackFilterParams& p) noexcept SONORA_RT {
    hp_.want_on = p.hp_on;
    hp_.want_steep = p.hp_steep;
    hp_.want_hz = std::max(1.0, static_cast<double>(p.hp_hz));
    lp_.want_on = p.lp_on;
    lp_.want_steep = p.lp_steep;
    lp_.want_hz = std::max(1.0, static_cast<double>(p.lp_hz));
}

void TrackFilterBank::reset_stage(Stage& st) noexcept SONORA_RT {
    st.steep = st.want_steep;
    st.log_hz = std::log(st.want_hz);
    st.phase = 0;
    for (auto& section : st.s) {
        for (SvfState& c : section) c.reset();
    }
    design(st);
}

void TrackFilterBank::snap() noexcept SONORA_RT {
    for (Stage* st : {&hp_, &lp_}) {
        reset_stage(*st);
        st->mix = st->want_on ? 1.0 : 0.0;
    }
}

bool TrackFilterBank::active() const noexcept { return !idle(hp_) || !idle(lp_); }

void TrackFilterBank::design(Stage& st) noexcept SONORA_RT {
    FilterSpec specs[5];
    const double hz = std::min(std::exp(st.log_hz), kMaxFreqRatio * rate_);
    st.sections = butterworth_sections(st.steep ? 4 : 2, st.high, hz, specs);
    for (int k = 0; k < st.sections; ++k) {
        st.d[k] = SvfState::derive(to_svf(design_bilinear(specs[k], rate_)));
    }
}

void TrackFilterBank::clear_channel(int c) noexcept SONORA_RT {
    if (c < 0 || c >= kMaxChannels) return;
    for (Stage* st : {&hp_, &lp_}) {
        for (auto& section : st->s) section[c].reset();
    }
}

bool TrackFilterBank::state_is_zero() const noexcept {
    for (const Stage* st : {&hp_, &lp_}) {
        for (const auto& section : st->s) {
            for (const SvfState& c : section) {
                if (c.ic1 != 0.0 || c.ic2 != 0.0) return false;
            }
        }
    }
    return true;
}

void TrackFilterBank::step(Stage& st) noexcept SONORA_RT {
    // No FTZ on the audio thread: a decay into silence would cross the
    // denormal range on every filtered track at once. Snapped on the
    // 32-sample grid, so the output still does not depend on block size.
    for (auto& section : st.s) {
        for (SvfState& c : section) {
            if (std::fabs(c.ic1) < kStateFloor) c.ic1 = 0.0;
            if (std::fabs(c.ic2) < kStateFloor) c.ic2 = 0.0;
        }
    }
    // A slope is a different filter, never morphed into: the stage fades
    // to dry, switches with clear state, and fades back in.
    if (st.mix == 0.0 && st.steep != st.want_steep) reset_stage(st);
    const double target = std::log(st.want_hz);
    const double diff = target - st.log_hz;
    if (diff == 0.0) return;
    st.log_hz = std::fabs(diff) < kLandLog ? target : st.log_hz + diff * glide_;
    design(st);
}

void TrackFilterBank::run_span(Stage& st, float* const* planes, int channels, std::uint32_t at,
                               std::uint32_t len) noexcept SONORA_RT {
    const double goal = st.want_on && st.steep == st.want_steep ? 1.0 : 0.0;
    double mix_end = st.mix;
    for (int c = 0; c < channels; ++c) {
        float* x = planes[c] + at;
        double m = st.mix;
        for (std::uint32_t i = 0; i < len; ++i) {
            const double in = x[i];
            double y = in;
            for (int k = 0; k < st.sections; ++k) y = st.s[k][c].tick(st.d[k], y);
            if (m != goal) m = goal > m ? std::min(goal, m + fade_step_) : std::max(goal, m - fade_step_);
            x[i] = static_cast<float>(m == 1.0 ? y : in + m * (y - in));
        }
        mix_end = m;
    }
    st.mix = mix_end;
}

void TrackFilterBank::run(Stage& st, float* const* planes, int channels,
                          std::uint32_t n) noexcept SONORA_RT {
    std::uint32_t at = 0;
    while (at < n) {
        if (idle(st)) {
            // Out and faded: nothing touched, and the next engagement
            // starts from clear state at the frequency it asks for.
            if (st.phase != 0 || st.steep != st.want_steep || st.log_hz != std::log(st.want_hz)) {
                reset_stage(st);
            }
            return;
        }
        if (st.phase == 0) step(st);
        const std::uint32_t len = std::min(kSubBlock - st.phase, n - at);
        run_span(st, planes, channels, at, len);
        st.phase = (st.phase + len) % kSubBlock;
        at += len;
        if (idle(st)) reset_stage(st);
    }
}

void TrackFilterBank::process(float* const* planes, int channels,
                              std::uint32_t n) noexcept SONORA_RT {
    channels = std::min(channels, kMaxChannels);
    if (channels <= 0) return;
    run(hp_, planes, channels, n);
    run(lp_, planes, channels, n);
}

}  // namespace sonora::dsp
