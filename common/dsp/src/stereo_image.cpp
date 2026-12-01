// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/stereo_image.h"

#include <cmath>

namespace sonora::dsp {

namespace {

// Far below kSilencePower: a running power under it is let go to zero so
// a decay never walks into subnormals.
constexpr double kFlush = 1e-30;

double flushed(double v) noexcept { return std::fabs(v) < kFlush ? 0.0 : v; }

float clamp(double v, double lim) noexcept {
    return static_cast<float>(v > lim ? lim : (v < -lim ? -lim : v));
}

// dB of a over b; a zero side reads as the clamp, never as an infinity.
float ratio_db(double a, double b, double lim) noexcept {
    if (b <= 0.0) return clamp(lim, lim);
    if (a <= 0.0) return clamp(-lim, lim);
    return clamp(10.0 * std::log10(a / b), lim);
}

}  // namespace

void StereoImage::prepare(double sample_rate) noexcept {
    corr_keep_ = std::exp(-1.0 / (kCorrelationSeconds * sample_rate));
    bal_keep_ = std::exp(-1.0 / (kBalanceSeconds * sample_rate));
    reset();
}

void StereoImage::reset() noexcept {
    ll_ = rr_ = lr_ = 0.0;
    el_ = er_ = em_ = es_ = 0.0;
}

void StereoImage::process(const float* l, const float* r, std::uint32_t frames) noexcept {
    const double ck = corr_keep_, cg = 1.0 - ck;
    const double bk = bal_keep_, bg = 1.0 - bk;
    double ll = ll_, rr = rr_, lr = lr_, el = el_, er = er_, em = em_, es = es_;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double a = l[i], b = r[i];
        const double pl = a * a, pr = b * b;
        const double m = 0.5 * (a + b), s = 0.5 * (a - b);
        ll = ck * ll + cg * pl;
        rr = ck * rr + cg * pr;
        lr = ck * lr + cg * (a * b);
        el = bk * el + bg * pl;
        er = bk * er + bg * pr;
        em = bk * em + bg * (m * m);
        es = bk * es + bg * (s * s);
    }
    ll_ = flushed(ll);
    rr_ = flushed(rr);
    lr_ = flushed(lr);
    el_ = flushed(el);
    er_ = flushed(er);
    em_ = flushed(em);
    es_ = flushed(es);
}

float StereoImage::correlation() const noexcept {
    const bool l_on = ll_ >= kSilencePower, r_on = rr_ >= kSilencePower;
    if (!l_on && !r_on) return kNoCorrelation;
    if (!l_on || !r_on) return 0.0f;
    return clamp(lr_ / std::sqrt(ll_ * rr_), 1.0);
}

float StereoImage::balance_lr_db() const noexcept {
    if (el_ < kSilencePower && er_ < kSilencePower) return 0.0f;
    return ratio_db(er_, el_, kBalanceClampDb);
}

float StereoImage::balance_ms_db() const noexcept {
    if (em_ < kSilencePower && es_ < kSilencePower) return kNoReading;
    return ratio_db(es_, em_, kMsClampDb);
}

}  // namespace sonora::dsp
