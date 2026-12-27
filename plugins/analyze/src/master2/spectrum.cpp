// SPDX-License-Identifier: GPL-3.0-or-later
#include "spectrum.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"

namespace sonora::analyze::master2 {

namespace {
constexpr double kBlockSeconds = 0.02;
constexpr double kGateMeanSquare = 1e-7;  // -70 dBFS: silence, as ADR-0046's pass

// 24 dB per octave each side: a band's neighbours do not count as its own.
class BandFilter {
public:
    BandFilter(Band band, double rate) {
        dsp::FilterSpec s[5];
        const double top = 0.45 * rate;
        const int hp = dsp::butterworth_sections(4, true, std::min(band.lo_hz, top), s);
        for (int i = 0; i < hp; ++i) c_[n_++] = dsp::design_matched(s[i], rate);
        const int lp = dsp::butterworth_sections(4, false, std::min(band.hi_hz, top), s);
        for (int i = 0; i < lp; ++i) c_[n_++] = dsp::design_matched(s[i], rate);
    }
    double tick(double x) {
        for (int i = 0; i < n_; ++i) x = s_[i].tick(c_[i], x);
        return x;
    }

private:
    dsp::BiquadCoeffs c_[4];
    dsp::BiquadState s_[4];
    int n_ = 0;
};
}  // namespace

double to_db(double power) { return 10.0 * std::log10(std::fmax(power, 1e-20)); }

bool mean_spectrum(const StereoBuffer& a, std::uint32_t size, std::vector<double>& power) {
    dsp::RealFft fft;
    if (a.left.size() != a.right.size() || a.left.size() < size || !fft.prepare(size)) return false;
    std::vector<double> window(size), x(size);
    for (std::uint32_t i = 0; i < size; ++i) window[i] = 0.5 - 0.5 * std::cos(dsp::kTwoPi * i / size);
    std::vector<std::complex<double>> bins(size / 2 + 1);
    power.assign(size / 2 + 1, 0.0);
    std::size_t frames = 0;
    for (std::size_t at = 0; at + size <= a.left.size(); at += size / 2) {
        double ms = 0.0;
        for (std::uint32_t i = 0; i < size; ++i) {
            const double l = a.left[at + i], r = a.right[at + i];
            ms += l * l + r * r;
        }
        if (ms / (2.0 * size) < kGateMeanSquare) continue;
        ++frames;
        for (const std::vector<float>* ch : {&a.left, &a.right}) {
            for (std::uint32_t i = 0; i < size; ++i) x[i] = (*ch)[at + i] * window[i];
            fft.forward(x.data(), bins.data());
            for (std::size_t k = 0; k < bins.size(); ++k) power[k] += std::norm(bins[k]);
        }
    }
    if (frames == 0) return false;
    for (double& p : power) p /= static_cast<double>(frames);
    return true;
}

std::vector<double> band_blocks(const StereoBuffer& a, Band band) {
    const auto block = static_cast<std::size_t>(std::lround(kBlockSeconds * a.sample_rate));
    BandFilter left(band, a.sample_rate), right(band, a.sample_rate);
    std::vector<double> out;
    out.reserve(a.left.size() / block);
    for (std::size_t at = 0; at + block <= a.left.size(); at += block) {
        double sum = 0.0;
        for (std::size_t i = at; i < at + block; ++i) {
            const double l = left.tick(a.left[i]), r = right.tick(a.right[i]);
            sum += l * l + r * r;
        }
        out.push_back(sum / (2.0 * static_cast<double>(block)));
    }
    return out;
}

std::vector<double> level_blocks(const StereoBuffer& a) {
    const auto block = static_cast<std::size_t>(std::lround(kBlockSeconds * a.sample_rate));
    std::vector<double> out;
    for (std::size_t at = 0; at + block <= a.left.size(); at += block) {
        double l = 0.0, r = 0.0;
        for (std::size_t i = at; i < at + block; ++i) {
            l += double(a.left[i]) * a.left[i];
            r += double(a.right[i]) * a.right[i];
        }
        out.push_back(std::max(l, r) / static_cast<double>(block));
    }
    return out;
}

double percentile_db(std::vector<double> power, double fraction) {
    if (power.empty()) return -200.0;
    const auto n = static_cast<std::size_t>(fraction * static_cast<double>(power.size() - 1));
    std::nth_element(power.begin(), power.begin() + static_cast<std::ptrdiff_t>(n), power.end());
    return to_db(power[n]);
}

}  // namespace sonora::analyze::master2
