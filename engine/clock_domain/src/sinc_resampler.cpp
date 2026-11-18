// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/sinc_resampler.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sonora::clock_domain {

namespace {
constexpr double kPi = 3.14159265358979323846;
// Below 1 so a follower running 1000 ppm fast does not fold its top octave
// back; 0.95 of Nyquist leaves 22.8 kHz at 48 kHz.
constexpr double kCutoff = 0.95;
constexpr uint32_t kAfter = SincResampler::kTaps - SincResampler::kBefore - 1;

double windowed_sinc(double u) {
    const double half = SincResampler::kTaps / 2.0;
    if (std::fabs(u) >= half) return 0.0;
    const double x = kPi * kCutoff * u;
    const double sinc = u == 0.0 ? 1.0 : std::sin(x) / x;
    const double w = 0.42 + 0.5 * std::cos(kPi * u / half) + 0.08 * std::cos(2.0 * kPi * u / half);
    return sinc * w;
}
}  // namespace

SincResampler::SincResampler(uint32_t channels, uint32_t max_out, double max_ratio)
    : channels_(std::max<uint32_t>(channels, 1)),
      // The taps either side, the most a period reads, and slack for the
      // fraction carried between periods.
      cap_(kTaps + static_cast<std::size_t>(std::ceil(max_out * max_ratio)) + 4),
      table_((kPhases + 1) * kTaps, 0.0f),
      hist_(cap_ * channels_, 0.0f),
      max_step_(static_cast<uint64_t>(std::llround(max_ratio * static_cast<double>(kOne)))) {
    build_table();
}

void SincResampler::build_table() {
    for (uint32_t p = 0; p <= kPhases; ++p) {
        const double frac = static_cast<double>(p) / kPhases;
        double row[kTaps];
        double sum = 0.0;
        for (uint32_t j = 0; j < kTaps; ++j) {
            row[j] = windowed_sinc(static_cast<double>(j) - kBefore - frac);
            sum += row[j];
        }
        // Unity gain at DC on every phase, so a ratio change never steps
        // the level.
        for (uint32_t j = 0; j < kTaps; ++j) table_[p * kTaps + j] = static_cast<float>(row[j] / sum);
    }
}

void SincResampler::set_ratio(double ratio) noexcept {
    const double q = ratio * static_cast<double>(kOne);
    uint64_t step = q <= 0.0 ? 1 : static_cast<uint64_t>(q + 0.5);
    step_ = std::min(std::max<uint64_t>(step, 1), max_step_);
}

double SincResampler::snap() noexcept {
    const uint64_t frac = pos_ & (kOne - 1);
    if (frac == 0) return 0.0;
    const uint64_t up = frac >= kOne / 2 ? kOne - frac : 0;
    const double moved = up != 0 ? static_cast<double>(up) / kOne : -static_cast<double>(frac) / kOne;
    pos_ = up != 0 ? pos_ + up : pos_ - frac;
    return moved;
}

uint32_t SincResampler::input_needed(uint32_t nframes) const noexcept {
    if (nframes == 0) return 0;
    const uint64_t last = pos_ + step_ * (nframes - 1);
    const std::size_t need = static_cast<std::size_t>(last >> 32) + kAfter + 1;
    return need > len_ ? static_cast<uint32_t>(need - len_) : 0;
}

void SincResampler::append(const float* interleaved, uint32_t frames) noexcept {
    const std::size_t n = std::min<std::size_t>(frames, cap_ - len_);
    for (uint32_t c = 0; c < channels_; ++c) {
        float* h = &hist_[c * cap_ + len_];
        for (std::size_t f = 0; f < n; ++f) h[f] = interleaved[f * channels_ + c];
    }
    len_ += n;
}

void SincResampler::append_silence(uint32_t frames) noexcept {
    const std::size_t n = std::min<std::size_t>(frames, cap_ - len_);
    for (uint32_t c = 0; c < channels_; ++c) std::fill_n(&hist_[c * cap_ + len_], n, 0.0f);
    len_ += n;
}

float SincResampler::tap(const float* x, uint64_t pos) const noexcept {
    const std::size_t i = static_cast<std::size_t>(pos >> 32);
    const uint32_t frac = static_cast<uint32_t>(pos & (kOne - 1));
    if (frac == 0 && step_ == kOne) return x[i];
    // 24 bits of the fraction pick the phase pair and the weight between.
    const uint64_t scaled = static_cast<uint64_t>(frac) * kPhases;
    const uint32_t phase = static_cast<uint32_t>(scaled >> 32);
    const float w = static_cast<float>(static_cast<double>(scaled & (kOne - 1)) / static_cast<double>(kOne));
    const float* a = &table_[phase * kTaps];
    const float* b = a + kTaps;
    const float* s = x + i - kBefore;
    float lo = 0.0f;
    float hi = 0.0f;
    for (uint32_t j = 0; j < kTaps; ++j) {
        lo += s[j] * a[j];
        hi += s[j] * b[j];
    }
    return lo + w * (hi - lo);
}

void SincResampler::render(float* const* out, uint32_t nframes) noexcept {
    const uint64_t start = pos_;
    for (uint32_t c = 0; c < channels_; ++c) {
        const float* x = &hist_[c * cap_];
        uint64_t p = start;
        for (uint32_t f = 0; f < nframes; ++f, p += step_) out[c][f] = tap(x, p);
    }
    pos_ = start + step_ * nframes;
    compact();
}

void SincResampler::compact() noexcept {
    const std::size_t whole = static_cast<std::size_t>(pos_ >> 32);
    if (whole <= kBefore) return;
    const std::size_t drop = std::min(whole - kBefore, len_);
    for (uint32_t c = 0; c < channels_; ++c) {
        float* h = &hist_[c * cap_];
        std::memmove(h, h + drop, (len_ - drop) * sizeof(float));
    }
    len_ -= drop;
    base_ += drop;
    pos_ -= static_cast<uint64_t>(drop) << 32;
}

double SincResampler::consumed() const noexcept {
    return static_cast<double>(base_) + static_cast<double>(pos_) / static_cast<double>(kOne);
}

}  // namespace sonora::clock_domain
