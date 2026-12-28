// SPDX-License-Identifier: GPL-3.0-or-later
#include "root_tail.h"

#include "root_band.h"

namespace sonora::native::root {

namespace {
constexpr double kFeedSeconds = 0.010;
constexpr double kResidueTau = 0.002;
constexpr double kLn1000 = 6.907755278982137;

// A band-pass of quality Q decays 60 dB in ln(1000) Q / (pi f).
double ring_q(double hz, double t60) noexcept { return std::fmax(0.5, dsp::kPi * hz * t60 / kLn1000); }
}  // namespace

void RootTail::prepare(double fs) noexcept {
    fs_ = fs;
    feed_step_ = 1.0 / (kFeedSeconds * fs);
    residue_fall_ = dsp::time_constant_coeff(kResidueTau, fs);
    reset();
}

void RootTail::reset() noexcept {
    rings_.fill(Ring{});
    current_ = -1;
    releases_ = 0;
    residue_ = 0.0;
}

void RootTail::take(double hz, double t60_s) noexcept {
    std::size_t pick = 0;
    for (std::size_t i = 0; i < kRings; ++i) {
        // The same note, still ringing: feed it again.
        if (rings_[i].hz > 0.0 && same_note(rings_[i].hz, hz)) {
            current_ = static_cast<int>(i);
            return;
        }
        // Else a free one, else the one released longest ago.
        const bool free = rings_[i].hz <= 0.0, picked_free = rings_[pick].hz <= 0.0;
        if ((free && !picked_free) || (free == picked_free && rings_[i].released < rings_[pick].released)) pick = i;
    }
    // Cut while it rings: what it was playing falls away instead of stopping.
    residue_ += rings_[pick].last;
    rings_[pick] = Ring{};
    rings_[pick].hz = hz;
    rings_[pick].t60 = t60_s;
    rings_[pick].filter.set(band_pass(hz, ring_q(hz, t60_s), fs_));
    current_ = static_cast<int>(pick);
}

void RootTail::release(double t60_s) noexcept {
    Ring& r = rings_[static_cast<std::size_t>(current_)];
    r.released = ++releases_;
    r.left = static_cast<std::uint32_t>((1.5 * t60_s + kFeedSeconds) * fs_) + 1;  // 90 dB down
    current_ = -1;
}

void RootTail::control(double hz, double t60_s, std::uint32_t frames) noexcept {
    const double want = t60_s > 0.0 ? hz : 0.0;
    if (current_ >= 0 && !(want > 0.0 && same_note(rings_[static_cast<std::size_t>(current_)].hz, want))) release(t60_);
    if (current_ < 0 && want > 0.0) take(want, t60_s);
    if (current_ >= 0) {
        Ring& r = rings_[static_cast<std::size_t>(current_)];
        // The ring's own Tail: one taken again may have rung since before the
        // knob moved.
        if (r.hz != want || r.t60 != t60_s) {
            r.hz = want;
            r.t60 = t60_s;
            r.filter.ramp_to(band_pass(want, ring_q(want, t60_s), fs_), frames);
        }
    }
    t60_ = t60_s;
}

double RootTail::tick(double x) noexcept {
    residue_ *= residue_fall_;
    double y = residue_;
    for (std::size_t i = 0; i < kRings; ++i) {
        Ring& r = rings_[i];
        if (r.hz <= 0.0) continue;
        if (static_cast<int>(i) == current_) {
            r.feed = std::fmin(1.0, r.feed + feed_step_);
        } else {
            r.feed = std::fmax(0.0, r.feed - feed_step_);
            if (--r.left == 0) {
                r = Ring{};
                continue;
            }
        }
        r.last = r.state.tick(r.filter.next(), x * r.feed);
        y += r.last;
    }
    return y;
}

}  // namespace sonora::native::root
