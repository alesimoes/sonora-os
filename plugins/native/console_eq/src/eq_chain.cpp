// SPDX-License-Identifier: GPL-3.0-or-later
#include "eq_chain.h"

#include <cmath>

namespace sonora::native::console_eq {

namespace {
constexpr double kGlideSeconds = 0.020;
}

void Glide::prepare(double sample_rate) noexcept {
    log_hz_.set_ramp_samples(static_cast<std::uint32_t>(std::lround(kGlideSeconds * sample_rate)));
}

void Glide::set(double hz, bool jump) noexcept {
    const double l = std::log(hz);
    if (jump) log_hz_.reset(l);
    else log_hz_.set_target(l);
}

double Glide::advance(std::uint32_t m) noexcept { return std::exp(log_hz_.advance(m)); }

void EqChain::prepare(double sample_rate, std::uint32_t channels) {
    rate_ = sample_rate;
    for (auto& g : glide_) {
        g.prepare(sample_rate);
        g.set(1000.0, true);
    }
    for (auto& e : engage_) {
        e.set_ramp_samples(static_cast<std::uint32_t>(std::lround(kGlideSeconds * sample_rate)));
        e.reset(0.0);
    }
    state_.assign(channels, {});
    active_ = {};
    closing_ = {};
    hp_from_ = hp_to_ = 0.0;
}

void EqChain::reset() noexcept {
    for (auto& ch : state_)
        for (auto& s : ch) s.reset();
}

void EqChain::select(int selector, double hz, bool jump) noexcept {
    dsp::LinearSmoother& e = engage_[static_cast<std::size_t>(selector)];
    const double on = hz > 0.0 ? 1.0 : 0.0;
    // A section coming back from OFF starts at its new corner, not where it was.
    if (hz > 0.0) glide_[static_cast<std::size_t>(selector)].set(hz, jump || e.current() == 0.0);
    if (jump) e.reset(on);
    else e.set_target(on);
}

bool EqChain::moving() const noexcept {
    for (const auto& g : glide_)
        if (g.moving()) return true;
    for (const auto& e : engage_)
        if (e.moving()) return true;
    return false;
}

bool EqChain::retune(const Settings& in, std::uint32_t m, bool jump) noexcept {
    const std::uint32_t step = jump ? 0 : m;
    double hz[kSelectorCount], on[kSelectorCount];
    for (int i = 0; i < kSelectorCount; ++i) {
        hz[i] = glide_[static_cast<std::size_t>(i)].advance(step);
        on[i] = engage_[static_cast<std::size_t>(i)].advance(step);
    }
    Settings s = in;
    s.hp_hz = hz[kSelHp];
    s.low_hz = hz[kSelLow];
    s.mid_hz = hz[kSelMid];
    s.high_hz = hz[kSelHigh];
    s.low_db *= on[kSelLow];
    s.mid_db *= on[kSelMid];
    hp_from_ = jump ? on[kSelHp] : hp_to_;
    hp_to_ = on[kSelHp];
    const bool hp = hp_from_ > 0.0 || hp_to_ > 0.0;
    const bool runs[kSectionCount] = {hp, hp, s.low_db != 0.0, s.mid_db != 0.0, s.high_db != 0.0};
    bool closing = false;
    for (int k = 0; k < kSectionCount; ++k) {
        const auto i = static_cast<std::size_t>(k);
        const bool was = active_[i], now = runs[k];
        // A section at 0 dB (or OFF) is not run, so a flat unit is exactly
        // flat; one that was running first ramps to 0 dB over one block.
        if (!now && (!was || closing_[i] || step == 0)) {
            active_[i] = closing_[i] = false;
            continue;
        }
        if (now && !was)
            for (auto& ch : state_) ch[i].reset();
        active_[i] = true;
        closing_[i] = !now;
        closing = closing || !now;
        const auto c = dsp::to_svf(dsp::design_matched(section_spec(s, k, rate_), rate_));
        // A band that starts running ramps from a pass-through, so its first
        // control block is not a step. The high pass crossfades instead.
        if (step == 0 || (!was && k < kLow)) {
            ramp_[i].set(c);
        } else {
            if (!was) ramp_[i].set({c.g, c.k, 1.0, 0.0, 0.0});
            ramp_[i].ramp_to(c, step);
        }
    }
    return closing;
}

void EqChain::process(double* work, std::size_t stride, std::uint32_t channels, std::uint32_t m) noexcept {
    const double hp_step = (hp_to_ - hp_from_) / static_cast<double>(m);
    const dsp::SvfState::Derived* d[kSectionCount];
    // The ramps are shared by the channels, so they advance once a sample.
    for (std::uint32_t i = 0; i < m; ++i) {
        for (int k = 0; k < kSectionCount; ++k)
            if (active_[static_cast<std::size_t>(k)]) d[k] = &ramp_[static_cast<std::size_t>(k)].next();
        const double hp = hp_from_ + hp_step * static_cast<double>(i + 1);
        for (std::uint32_t c = 0; c < channels; ++c) {
            double& v = work[c * stride + i];
            auto& st = state_[c];
            if (active_[kHp2]) {
                const double y = st[kHp1].tick(*d[kHp1], st[kHp2].tick(*d[kHp2], v));
                v += hp * (y - v);
            }
            for (int k = kLow; k < kSectionCount; ++k)
                if (active_[static_cast<std::size_t>(k)])
                    v = st[static_cast<std::size_t>(k)].tick(*d[k], v);
        }
    }
    hp_from_ = hp_to_;
}

}  // namespace sonora::native::console_eq
