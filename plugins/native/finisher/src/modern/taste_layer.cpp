// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/taste_layer.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

namespace {

// The pass-through with the poles of `c`: only the output mix differs.
dsp::SvfCoeffs through(const dsp::SvfCoeffs& c) noexcept {
    return {c.g, c.k, 1.0, 0.0, 0.0};
}

bool passes(const dsp::SvfCoeffs& c) noexcept {
    return c.m0 == 1.0 && c.m1 == 0.0 && c.m2 == 0.0;
}

}  // namespace

bool TasteLayer::prepare(const std::vector<TonalDesign>& designs, double sample_rate, std::uint32_t channels,
                         double ramp_ms) {
    if (designs.empty() || channels == 0 || channels > kMaxChannels || !(sample_rate > 0.0)) return false;
    rows_.assign(designs.size(), Row{});
    for (std::size_t k = 0; k < designs.size(); ++k)
        for (std::size_t s = 0; s < kTonalSlots; ++s) {
            const TonalSection& sec = designs[k][s];
            rows_[k].on[s] = sec.on;
            if (sec.on) rows_[k].c[s] = dsp::to_svf(dsp::design_matched(sec.spec, sample_rate));
        }
    channels_ = channels;
    ramp_samples_ = static_cast<std::uint32_t>(std::lround(std::max(0.0, ramp_ms) * 0.001 * sample_rate));
    snap(0);
    return true;
}

void TasteLayer::snap(std::size_t key) noexcept {
    if (key >= rows_.size()) key = 0;
    for (std::size_t s = 0; s < kTonalSlots; ++s) {
        const bool on = !rows_.empty() && rows_[key].on[s];
        ramp_[s].set(on ? rows_[key].c[s] : dsp::SvfCoeffs{});
        live_[s] = on;
        for (dsp::SvfState& st : state_[s]) st.reset();
    }
    target_ = pending_ = key;
}

void TasteLayer::reset() noexcept { snap(pending_); }

bool TasteLayer::moving() const noexcept {
    for (const dsp::SvfRamp& r : ramp_)
        if (r.moving()) return true;
    return false;
}

bool TasteLayer::idle() const noexcept {
    for (bool l : live_)
        if (l) return false;
    return true;
}

void TasteLayer::start(std::size_t key) noexcept {
    const Row& row = rows_[key];
    for (std::size_t s = 0; s < kTonalSlots; ++s) {
        if (row.on[s]) {
            if (!live_[s]) {
                // From the pass-through with the new poles: the state starts
                // empty, but its output is faded in from zero by the ramp.
                ramp_[s].set(through(row.c[s]));
                for (dsp::SvfState& st : state_[s]) st.reset();
            }
            ramp_[s].ramp_to(row.c[s], ramp_samples_);
            live_[s] = true;
        } else if (live_[s]) {
            ramp_[s].ramp_to(through(ramp_[s].current()), ramp_samples_);
        }
    }
    target_ = key;
}

void TasteLayer::select(std::size_t key) noexcept {
    if (rows_.empty()) return;
    pending_ = key < rows_.size() ? key : 0;
    if (pending_ != target_ && !moving()) start(pending_);
}

void TasteLayer::process(float* const* io, std::uint32_t frames) noexcept {
    if (rows_.empty()) return;
    if (pending_ != target_ && !moving()) start(pending_);
    std::array<std::size_t, kTonalSlots> live{};
    std::size_t n = 0;
    for (std::size_t s = 0; s < kTonalSlots; ++s)
        if (live_[s]) live[n++] = s;
    if (n == 0) return;
    const std::uint32_t chs = channels_;
    for (std::uint32_t i = 0; i < frames; ++i) {
        double x[kMaxChannels] = {0.0, 0.0};
        for (std::uint32_t c = 0; c < chs; ++c) x[c] = io[c][i];
        for (std::size_t j = 0; j < n; ++j) {
            const std::size_t s = live[j];
            const dsp::SvfState::Derived& d = ramp_[s].next();
            for (std::uint32_t c = 0; c < chs; ++c) x[c] = state_[s][c].tick(d, x[c]);
        }
        for (std::uint32_t c = 0; c < chs; ++c) io[c][i] = static_cast<float>(x[c]);
    }
    // A section ramped out to the pass-through leaves the bank.
    for (std::size_t j = 0; j < n; ++j) {
        const std::size_t s = live[j];
        if (!ramp_[s].moving() && passes(ramp_[s].current())) {
            live_[s] = false;
            for (dsp::SvfState& st : state_[s]) st.reset();
        }
    }
}

}  // namespace sonora::finisher::modern
