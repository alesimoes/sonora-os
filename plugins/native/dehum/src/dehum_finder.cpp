// SPDX-License-Identifier: GPL-3.0-or-later
#include "dehum_finder.h"

#include <algorithm>

namespace sonora::native::dehum {

namespace {
// A scan has found a hum when the harmonics 1..48 line up this well (1 is a
// pure stationary hum, a noise floor reads 1/48); under a loud guitar a real
// hum still reads 0.3 to 0.5 (spike, ADR-0370).
constexpr double kAcceptScore = 0.12;
// In Auto, the better family must beat the other by this factor: a 60 Hz hum
// seen from the 50 Hz frame lines up at every sixth harmonic (the shared
// 300 Hz multiples) and scores about a sixth.
constexpr double kClearWinner = 1.5;
// A locked tracker whose template is no longer coherent for this long has
// lost its hum (cable pulled, lamp off): search again.
constexpr double kLostSeconds = 8.0;
constexpr double kLostCoherence = 0.02;
constexpr double kLearnSeconds = 3.0;
constexpr double kLearnBoost = 4.0;
constexpr double kNominal[2] = {50.0, 60.0};
}  // namespace

bool HumFinder::prepare(double sample_rate, std::uint32_t channels) {
    fs_ = sample_rate;
    ch_ = channels;
    for (auto& t : trk_) {
        if (!t.prepare(sample_rate, channels)) return false;
    }
    reset();
    return true;
}

void HumFinder::start_search() noexcept {
    ++epoch_;
    active_ = -1;
    lost_ = 0;
    for (std::uint32_t i = 0; i < 2; ++i) {
        trk_[i].reset(kNominal[i]);
        trk_[i].set_adapt(adapt_);
        trk_[i].set_hold(hold_);
        trk_[i].set_boost(1.0);
        // Auto decides between the two; a chosen mains accepts by itself.
        trk_[i].set_auto_accept(mains_ == kAuto ? 0.0 : kAcceptScore);
    }
    if (mains_ != kAuto) active_ = static_cast<int>(mains_) - 1;
    learn_left_ = 0;
}

void HumFinder::reset() noexcept { start_search(); }

void HumFinder::configure(std::uint32_t mains, double adapt_s, bool hold) noexcept {
    if (mains != mains_) {
        mains_ = mains;
        adapt_ = adapt_s;
        hold_ = hold;
        start_search();
        return;
    }
    adapt_ = adapt_s;
    hold_ = hold;
    for (auto& t : trk_) {
        t.set_adapt(adapt_s);
        t.set_hold(hold);
    }
}

void HumFinder::learn() noexcept {
    learn_left_ = static_cast<std::uint64_t>(kLearnSeconds * fs_);
    for (auto& t : trk_) t.set_boost(kLearnBoost);
}

void HumFinder::push(const float* const* x, std::uint32_t frames) noexcept {
    if (active_ >= 0) {
        trk_[active_].push(x, frames);
        if (trk_[active_].state() == dsp::HumState::Tracking && trk_[active_].coherence() < kLostCoherence) {
            lost_ += frames;
            if (lost_ > static_cast<std::uint64_t>(kLostSeconds * fs_)) start_search();
        } else {
            lost_ = 0;
        }
    } else {
        for (std::uint32_t i = 0; i < 2; ++i) {
            if (candidate(i)) trk_[i].push(x, frames);
        }
    }
    if (learn_left_ > 0) {
        learn_left_ = learn_left_ > frames ? learn_left_ - frames : 0;
        if (learn_left_ == 0) {
            for (auto& t : trk_) t.set_boost(1.0);
        }
    }
}

std::uint32_t HumFinder::next_cost() const noexcept {
    if (active_ >= 0) return trk_[active_].next_cost();
    return std::max(trk_[0].next_cost(), trk_[1].next_cost());
}

bool HumFinder::step() noexcept {
    if (active_ >= 0) return trk_[active_].step();
    bool did = false;
    for (std::uint32_t i = 0; i < 2 && !did; ++i) {
        if (candidate(i)) did = trk_[i].step();
    }
    decide();
    return did;
}

// Auto: when both scans are in, the better one is taken if it is a clear win.
void HumFinder::decide() noexcept {
    if (mains_ != kAuto || active_ >= 0) return;
    if (!trk_[0].acq_ready() || !trk_[1].acq_ready()) return;
    const std::uint32_t best = trk_[1].acq_score() > trk_[0].acq_score() ? 1u : 0u;
    const double hi = trk_[best].acq_score(), lo = trk_[1 - best].acq_score();
    if (hi >= kAcceptScore && hi >= kClearWinner * lo) {
        trk_[best].accept();
        active_ = static_cast<int>(best);
        lost_ = 0;
        // The other one is dropped; its state is not used again until search.
    } else {
        trk_[0].restart_acquisition();
        trk_[1].restart_acquisition();
    }
}

double HumFinder::f0() const noexcept {
    if (active_ >= 0) return trk_[active_].f0();
    return mains_ == kAuto ? 0.0 : kNominal[mains_ - 1];
}

int HumFinder::status() const noexcept {
    if (active_ < 0) return 0;
    return trk_[active_].locked() ? 2 : 1;
}

std::uint32_t HumFinder::locked_harmonics(std::uint32_t max_n) const noexcept {
    return active_ >= 0 ? trk_[active_].locked_harmonics(max_n) : 0;
}

}  // namespace sonora::native::dehum
