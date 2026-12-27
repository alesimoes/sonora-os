// SPDX-License-Identifier: GPL-3.0-or-later
#include "leveller.h"

#include <cmath>
#include <complex>
#include <utility>

#include "sonora/dsp/math.h"

namespace sonora::native::mastering2 {

namespace {
constexpr double kLowHz = 40.0, kHighHz = 250.0;
constexpr double kAverageSeconds = 3.0;
constexpr double kMoveSeconds = 1.0;
constexpr double kSettleSeconds = 1.5;  // the correction comes in over this much listening
constexpr double kDeadDb = 0.25;
constexpr double kBellLimitDb = 6.0;
// A band this far under the line holds no note: raising it raises rumble.
constexpr double kHoleDb = 12.0, kHoleFadeDb = 3.0;
constexpr double kSilence = 1e-7;  // -70 dBFS over the bands: nothing plays

double magnitude_db(const dsp::BiquadCoeffs& c, double hz, double rate) noexcept {
    return 20.0 * std::log10(std::abs(dsp::response(c, hz, rate)));
}
dsp::FilterSpec bell(std::uint32_t band, double gain_db) noexcept {
    return {dsp::Shape::Peak, Leveller::band_hz(band), Leveller::kQ, gain_db};
}
}  // namespace

double Leveller::band_hz(std::uint32_t band) noexcept {
    return kLowHz * std::pow(kHighHz / kLowHz, static_cast<double>(band) / (kBands - 1));
}

void Leveller::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        listen_c_[b] = dsp::design_matched({dsp::Shape::BandPass, band_hz(b), kQ, 0.0}, sample_rate);
    }
    solve_interaction();
    reset();
}

// Neighbouring bells overlap: asking for +3 dB at one band with a bell of
// +3 dB gives more, or less, by what its neighbours do. In dB the overlap is
// close to linear in the gains (Välimäki and Liski 2017), so one matrix, the
// response of a 1 dB bell of each band at every centre, inverted here.
void Leveller::solve_interaction() noexcept {
    double a[kBands][2 * kBands] = {};
    for (std::uint32_t i = 0; i < kBands; ++i) {
        for (std::uint32_t j = 0; j < kBands; ++j) {
            a[i][j] = magnitude_db(dsp::design_matched(bell(j, 1.0), rate_), band_hz(i), rate_);
        }
        a[i][kBands + i] = 1.0;
    }
    // Gauss-Jordan with row exchange. The matrix is diagonally heavy (1 on the
    // diagonal, 0.3 beside it), so it is never singular.
    for (std::uint32_t k = 0; k < kBands; ++k) {
        std::uint32_t best = k;
        for (std::uint32_t i = k + 1; i < kBands; ++i) {
            if (std::fabs(a[i][k]) > std::fabs(a[best][k])) best = i;
        }
        for (std::uint32_t j = 0; j < 2 * kBands; ++j) std::swap(a[k][j], a[best][j]);
        const double pivot = a[k][k];
        for (std::uint32_t j = 0; j < 2 * kBands; ++j) a[k][j] /= pivot;
        for (std::uint32_t i = 0; i < kBands; ++i) {
            if (i == k) continue;
            const double f = a[i][k];
            for (std::uint32_t j = 0; j < 2 * kBands; ++j) a[i][j] -= f * a[k][j];
        }
    }
    for (std::uint32_t i = 0; i < kBands; ++i) {
        for (std::uint32_t j = 0; j < kBands; ++j) inverse_[i][j] = a[i][kBands + j];
    }
}

void Leveller::reset() noexcept {
    for (auto& band : listen_s_) {
        for (auto& s : band) s.reset();
    }
    sum_.fill(0.0);
    count_ = 0;
    power_.fill(0.0);
    weight_ = heard_ = 0.0;
    wanted_.fill(0.0);
    bell_.fill(0.0);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        ramp_[b].set(dsp::to_svf(dsp::design_matched(bell(b, 0.0), rate_)));
        now_[b] = ramp_[b].next();
        for (auto& ch : state_) ch[b].reset();
    }
}

void Leveller::set_corridor(const float* db) noexcept {
    has_corridor_ = db != nullptr;
    if (db == nullptr) return;
    double mean = 0.0;
    for (std::uint32_t b = 0; b < kBands; ++b) mean += db[b] / static_cast<double>(kBands);
    for (std::uint32_t b = 0; b < kBands; ++b) corridor_[b] = db[b] - mean;
}

void Leveller::listen(double mid, bool paused) noexcept {
    // The filters run through a pause, so that they come out of it settled.
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double y = listen_s_[b][1].tick(listen_c_[b], listen_s_[b][0].tick(listen_c_[b], mid));
        if (!paused) sum_[b] += y * y;
    }
    if (!paused) ++count_;
}

void Leveller::deviation(const Bands& level, Bands& out) const noexcept {
    if (has_corridor_) {
        double mean = 0.0;
        for (const double l : level) mean += l / kBands;
        for (std::uint32_t b = 0; b < kBands; ++b) out[b] = level[b] - mean - corridor_[b];
        return;
    }
    // The line, twice: the second time without the bands the first one found
    // empty, which would tilt it. The bands are evenly spaced in log
    // frequency, so their index is the abscissa.
    bool used[kBands];
    for (bool& u : used) u = true;
    for (int pass = 0; pass < 2; ++pass) {
        double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            if (!used[b]) continue;
            const double x = b;
            n += 1.0;
            sx += x;
            sy += level[b];
            sxx += x * x;
            sxy += x * level[b];
        }
        const double det = n * sxx - sx * sx;
        const double slope = det > 0.0 ? (n * sxy - sx * sy) / det : 0.0;
        const double base = n > 0.0 ? (sy - slope * sx) / n : 0.0;
        std::uint32_t left = 0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            out[b] = level[b] - (base + slope * b);
            used[b] = out[b] > -kHoleDb;
            left += used[b] ? 1u : 0u;
        }
        if (left < 3) return;  // one or two notes make no line: keep the first
    }
}

void Leveller::update(double amount) noexcept {
    double total = 0.0;
    for (const double s : sum_) total += s;
    if (count_ > 0 && total / count_ > kSilence) {
        const double seconds = count_ / rate_;
        const double take = 1.0 - std::exp(-seconds / kAverageSeconds);
        for (std::uint32_t b = 0; b < kBands; ++b) power_[b] += take * (sum_[b] / count_ - power_[b]);
        weight_ += take * (1.0 - weight_);
        heard_ += seconds;
    }
    const bool heard_something = count_ > 0 && total / count_ > kSilence;
    sum_.fill(0.0);
    count_ = 0;

    Bands target{};
    if (amount > 0.0 && weight_ > 0.0) {
        // Silence, or a hit all through: hold.
        if (!heard_something) return;
        Bands level, off;
        for (std::uint32_t b = 0; b < kBands; ++b) level[b] = 10.0 * std::log10(power_[b] / weight_ + 1e-20);
        deviation(level, off);
        const double trust = dsp::clamp(heard_ / kSettleSeconds, 0.0, 1.0) * amount;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            const double past = std::fmax(0.0, std::fabs(off[b]) - kDeadDb);
            double c = std::fmin(past, kRangeDb) * (off[b] > 0.0 ? -1.0 : 1.0);
            if (c > 0.0) c *= boost_floor(band_hz(b)) * dsp::clamp((off[b] + kHoleDb) / kHoleFadeDb, 0.0, 1.0);
            target[b] = c * trust;
        }
    }
    const double move = 1.0 - std::exp(-static_cast<double>(kUpdate) / (kMoveSeconds * rate_));
    for (std::uint32_t b = 0; b < kBands; ++b) wanted_[b] += move * (target[b] - wanted_[b]);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        double g = 0.0;
        for (std::uint32_t j = 0; j < kBands; ++j) g += inverse_[b][j] * wanted_[j];
        if (g > 0.0) g *= boost_floor(band_hz(b));
        g = dsp::clamp(g, -kBellLimitDb, kBellLimitDb);
        if (std::fabs(g - bell_[b]) < 0.002) continue;
        bell_[b] = g;
        ramp_[b].ramp_to(dsp::to_svf(dsp::design_matched(bell(b, g), rate_)), kUpdate);
    }
}

void Leveller::advance() noexcept {
    for (std::uint32_t b = 0; b < kBands; ++b) now_[b] = ramp_[b].next();
}

double Leveller::apply(std::uint32_t channel, double x) noexcept {
    for (std::uint32_t b = 0; b < kBands; ++b) x = state_[channel][b].tick(now_[b], x);
    return x;
}

}  // namespace sonora::native::mastering2
