// SPDX-License-Identifier: GPL-3.0-or-later
#include "voices.h"

#include <cmath>
#include <limits>

#include "sonora/dsp/math.h"

namespace sonora::native::dt {

namespace {
constexpr double kStealSeconds = 0.012;
constexpr double kLateFadeSeconds = 0.001;
constexpr double kTailFadeSeconds = 0.020;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

double raised_cosine(double x) noexcept SONORA_RT {
    return 0.5 - 0.5 * std::cos(dsp::kPi * (x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x)));
}
}  // namespace

void Voices::prepare(double rate) noexcept {
    fade_frames_ = static_cast<std::int64_t>(std::llround(kStealSeconds * rate));
    late_frames_ = static_cast<std::int64_t>(std::llround(kLateFadeSeconds * rate));
    tail_frames_ = static_cast<std::int64_t>(std::llround(kTailFadeSeconds * rate));
    reset();
}

void Voices::reset() noexcept {
    for (Voice& v : voices_) v.sample = nullptr;
    started_ = 0;
}

// A 16-tap Hann-windowed sinc, computed once per voice: the fraction does
// not change while it plays. Unity gain at DC.
void Voices::set_fraction(Voice& v, double frac) noexcept {
    v.whole = frac < 1e-6 || frac > 1.0 - 1e-6;
    if (v.whole) return;
    double sum = 0.0, w[kTaps];
    for (int k = 0; k < kTaps; ++k) {
        const double d = static_cast<double>(k - (kTaps / 2 - 1)) - frac;
        const double a = dsp::kPi * d;
        w[k] = (std::sin(a) / a) * (0.5 + 0.5 * std::cos(a / (kTaps / 2)));
        sum += w[k];
    }
    for (int k = 0; k < kTaps; ++k) v.taps[k] = static_cast<float>(w[k] / sum);
}

void Voices::start(const PlayKit* kit, const PlaySample& sample, double start, float gain, std::int64_t length,
                   std::int64_t now) noexcept {
    Voice* slot = &voices_[0];
    for (Voice& v : voices_) {
        if (v.sample == nullptr) {
            slot = &v;
            break;
        }
        if (v.order < slot->order) slot = &v;
    }
    // Output frame n reads sample position n - start = (n - first) + frac.
    const double ceiled = std::ceil(start - 1e-6);
    double frac = ceiled - start;
    if (frac < 0.0) frac = 0.0;
    const std::int64_t first = static_cast<std::int64_t>(ceiled);
    const std::int64_t audible = first > now ? first : now;
    for (Voice& v : voices_) {
        if (v.sample != nullptr && audible < v.fade_from) v.fade_from = audible;
    }
    slot->kit = kit;
    slot->sample = &sample;
    slot->first = first;
    slot->audible = audible;
    slot->late = first < now;
    slot->fade_from = kNever;
    slot->order = ++started_;
    slot->gain = gain;
    const auto frames = static_cast<std::int64_t>(sample.frames);
    slot->end = length < frames ? length : frames;
    set_fraction(*slot, frac);
}

void Voices::render(std::int64_t n, float out[2]) noexcept {
    for (Voice& v : voices_) {
        if (v.sample == nullptr || n < v.audible) continue;
        const PlaySample& s = *v.sample;
        const std::int64_t i = n - v.first;
        const std::int64_t frames = static_cast<std::int64_t>(s.frames);
        const std::int64_t end = v.end;
        if (i >= end || (v.fade_from != kNever && n - v.fade_from >= fade_frames_)) {
            v.sample = nullptr;
            continue;
        }
        double g = v.gain;
        if (v.fade_from != kNever && n >= v.fade_from) {
            g *= 1.0 - raised_cosine(static_cast<double>(n - v.fade_from) / static_cast<double>(fade_frames_));
        }
        if (v.late && n - v.audible < late_frames_) {
            g *= raised_cosine(static_cast<double>(n - v.audible) / static_cast<double>(late_frames_));
        }
        const std::int64_t tail = end / 4 < tail_frames_ ? end / 4 : tail_frames_;
        if (tail > 0 && end - i < tail) g *= raised_cosine(static_cast<double>(end - i) / static_cast<double>(tail));
        for (int c = 0; c < 2; ++c) {
            const float* x = s.ch[c].data();
            double y = 0.0;
            if (v.whole) {
                y = x[i];
            } else {
                for (int k = 0; k < kTaps; ++k) {
                    const std::int64_t at = i + k - (kTaps / 2 - 1);
                    if (at >= 0 && at < frames) y += static_cast<double>(v.taps[k]) * x[at];
                }
            }
            out[c] += static_cast<float>(g * y);
        }
    }
}

}  // namespace sonora::native::dt
