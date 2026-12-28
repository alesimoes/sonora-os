// SPDX-License-Identifier: GPL-3.0-or-later
#include "hit_weight.h"

#include <cmath>
#include <complex>

#include "leveller.h"
#include "sonora/dsp/math.h"

namespace sonora::native::mastering2 {

namespace {
// Wide enough to answer within the look-ahead: at 60 Hz a bell of Q 1.4 lags
// by 7 ms, one narrow enough to name the note by 20.
constexpr double kToneHz[] = {50.0, 72.0, 104.0, 150.0};
constexpr double kToneQ = 1.4;
constexpr double kFastSeconds = 0.004, kSlowSeconds = 0.120, kToneSeconds = 0.006;
constexpr double kOnset = 3.1622776601683795;  // +5 dB
constexpr double kQuietest = 1e-5;             // -50 dBFS
constexpr double kStartSeconds = 0.15;         // until the slow average means something
constexpr double kShortest = 0.060, kLongest = 0.250;
constexpr double kReadSeconds = 0.040;         // the fundamental is refined this long
constexpr double kBeforeSeconds = 0.012;       // before the detector noticed
constexpr double kOpenSeconds = 0.003, kCloseSeconds = 0.060;
constexpr double kBellQ = 1.6;
// The shelf that takes back the bell's lower skirt: its gain is the bell's at
// 38 Hz, negated.
constexpr double kShelfHz = 46.0, kShelfQ = 1.0, kSkirtHz = 38.0;

double keep(double seconds, double rate) noexcept { return dsp::time_constant_coeff(seconds, rate); }
}  // namespace

void HitWeight::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    dt_ = kControl / sample_rate;
    low_c_[0] = dsp::design_matched({dsp::Shape::HighPass, 35.0, 0.7071067811865476, 0.0}, sample_rate);
    low_c_[1] = dsp::design_matched({dsp::Shape::LowPass, 180.0, 0.7071067811865476, 0.0}, sample_rate);
    for (std::uint32_t t = 0; t < kTones; ++t) {
        tone_c_[t] = dsp::design_matched({dsp::Shape::BandPass, kToneHz[t], kToneQ, 0.0}, sample_rate);
    }
    fast_keep_ = keep(kFastSeconds, sample_rate);
    slow_keep_ = keep(kSlowSeconds, sample_rate);
    tone_keep_ = keep(kToneSeconds, sample_rate);
    const long back = std::lround(kBeforeSeconds / dt_);
    history_back_ = back < 1 ? 1u : (back >= static_cast<long>(kHistory) ? kHistory - 1 : static_cast<std::uint32_t>(back));
    reset();
}

void HitWeight::reset() noexcept {
    for (auto& s : low_s_) s.reset();
    for (auto& s : tone_s_) s.reset();
    fast_ = slow_ = 0.0;
    for (double& t : tone_) t = 0.0;
    for (auto& row : history_) {
        for (double& v : row) v = 0.0;
    }
    history_pos_ = 0;
    heard_ = age_ = before_ = top_ = open_ = 0.0;
    hit_ = false;
    hz_ = 80.0;
    flat_ = true;
    bell_.set(dsp::to_svf(dsp::design_matched({dsp::Shape::Peak, hz_, kBellQ, 0.0}, rate_)));
    shelf_.set(dsp::to_svf(dsp::design_matched({dsp::Shape::LowShelf, kShelfHz, kShelfQ, 0.0}, rate_)));
    bell_now_ = bell_.next();
    shelf_now_ = shelf_.next();
    for (auto& ch : state_) {
        for (auto& s : ch) s.reset();
    }
}

void HitWeight::listen(double mid) noexcept {
    const double low = low_s_[1].tick(low_c_[1], low_s_[0].tick(low_c_[0], mid));
    const double p = low * low;
    fast_ = p + fast_keep_ * (fast_ - p);
    slow_ = p + slow_keep_ * (slow_ - p);
    for (std::uint32_t t = 0; t < kTones; ++t) {
        const double y = tone_s_[t].tick(tone_c_[t], mid);
        const double q = y * y;
        tone_[t] = q + tone_keep_ * (tone_[t] - q);
    }
}

// The centroid, in log frequency, of what rose: the note that was already
// sounding does not pull it.
void HitWeight::read_fundamental(bool first) noexcept {
    double sum = 0.0, moment = 0.0;
    for (std::uint32_t t = 0; t < kTones; ++t) {
        const double rise = std::fmax(0.0, tone_[t] - before_tone_[t]);
        sum += rise;
        moment += rise * std::log(kToneHz[t]);
    }
    if (!(sum > 0.0)) return;
    const double hz = std::exp(moment / sum);
    // 6.5 ms per e-fold: the first readings are of an attack, not of a note.
    hz_ += (hz - hz_) * (first ? 1.0 : 1.0 - std::exp(-dt_ / 0.0065));
}

void HitWeight::detect() noexcept {
    // Counted from the first signal: silence teaches the slow average nothing,
    // and counting it made the first hits depend on how long the host had run
    // the stage before anything played.
    if (heard_ > 0.0 || fast_ > kQuietest) heard_ += dt_;
    age_ += dt_;
    const std::uint32_t oldest = (history_pos_ + kHistory - history_back_) % kHistory;
    if (!hit_ && heard_ > kStartSeconds && age_ > kShortest && fast_ > kQuietest && fast_ > kOnset * slow_) {
        hit_ = true;
        age_ = 0.0;
        before_ = slow_;
        top_ = fast_;
        for (std::uint32_t t = 0; t < kTones; ++t) before_tone_[t] = history_[oldest][t];
        read_fundamental(true);
    } else if (hit_) {
        top_ = std::fmax(top_, fast_);
        if (age_ < kReadSeconds) read_fundamental(false);
        const bool gone = fast_ < 0.1 * top_ || fast_ < 2.0 * before_;
        if (age_ > kShortest && (gone || age_ > kLongest)) {
            hit_ = false;
            age_ = 0.0;
        }
    }
    for (std::uint32_t t = 0; t < kTones; ++t) history_[history_pos_][t] = tone_[t];
    history_pos_ = (history_pos_ + 1) % kHistory;
}

void HitWeight::update(double gain_db) noexcept {
    detect();
    const double aim = hit_ ? 1.0 : 0.0;
    open_ = aim + (open_ - aim) * std::exp(-dt_ / (aim > open_ ? kOpenSeconds : kCloseSeconds));
    if (!hit_ && open_ < 1e-3) open_ = 0.0;
    double g = gain_db * open_;
    if (g > 0.0) g *= boost_floor(hz_);
    if (g == 0.0 && flat_) return;
    flat_ = g == 0.0;
    const dsp::BiquadCoeffs bell = dsp::design_matched({dsp::Shape::Peak, hz_, kBellQ, g}, rate_);
    // Only a boost has a floor to respect.
    const double skirt = g > 0.0 ? 20.0 * std::log10(std::abs(dsp::response(bell, kSkirtHz, rate_))) : 0.0;
    bell_.ramp_to(dsp::to_svf(bell), kControl);
    shelf_.ramp_to(dsp::to_svf(dsp::design_matched({dsp::Shape::LowShelf, kShelfHz, kShelfQ, -skirt}, rate_)),
                   kControl);
}

void HitWeight::advance() noexcept {
    bell_now_ = bell_.next();
    shelf_now_ = shelf_.next();
}

double HitWeight::apply(std::uint32_t channel, double x) noexcept {
    return state_[channel][1].tick(shelf_now_, state_[channel][0].tick(bell_now_, x));
}

}  // namespace sonora::native::mastering2
