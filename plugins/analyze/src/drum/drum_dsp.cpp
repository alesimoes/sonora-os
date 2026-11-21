// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_dsp.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::drum {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Biquad {
    double b0, b1, b2, a1, a2;
};

Biquad rbj_bandpass(double f0, double q, double rate) {
    const double w = 2.0 * kPi * f0 / rate, al = std::sin(w) / (2.0 * q), a0 = 1.0 + al;
    return {al / a0, 0.0, -al / a0, -2.0 * std::cos(w) / a0, (1.0 - al) / a0};
}

void run(const Biquad& c, std::vector<double>& x) {
    double z1 = 0.0, z2 = 0.0;
    for (double& v : x) {
        const double y = c.b0 * v + z1;
        z1 = c.b1 * v - c.a1 * y + z2;
        z2 = c.b2 * v - c.a2 * y;
        v = y;
    }
}

}  // namespace

std::vector<float> bandpass_zero_phase(const std::vector<float>& x, double lo_hz, double hi_hz, double rate) {
    hi_hz = std::min(hi_hz, 0.45 * rate);
    const double f0 = std::sqrt(lo_hz * hi_hz), q = std::max(0.3, f0 / (hi_hz - lo_hz));
    const Biquad c = rbj_bandpass(f0, q, rate);
    std::vector<double> y(x.begin(), x.end());
    run(c, y);
    std::reverse(y.begin(), y.end());
    run(c, y);
    std::reverse(y.begin(), y.end());
    return std::vector<float>(y.begin(), y.end());
}

std::vector<double> hit_power_spectrum(const std::vector<float>& x, std::size_t begin, std::size_t len,
                                       double flat_ms, std::size_t fft_size, double rate) {
    sonora::dsp::Fft fft;
    fft.prepare(static_cast<std::uint32_t>(fft_size));
    std::vector<std::complex<double>> buf(fft_size);
    len = std::min(len, fft_size);
    const std::size_t flat = std::min(len, static_cast<std::size_t>(flat_ms * 1e-3 * rate));
    for (std::size_t i = 0; i < len; ++i) {
        const double v = begin + i < x.size() ? double(x[begin + i]) : 0.0;
        double w = 1.0;
        if (i >= flat) w = 0.5 * (1.0 + std::cos(kPi * double(i - flat) / double(std::max<std::size_t>(len - flat, 1))));
        buf[i] = v * w;
    }
    fft.forward(buf.data());
    std::vector<double> p(fft_size / 2 + 1);
    for (std::size_t k = 0; k < p.size(); ++k) p[k] = std::norm(buf[k]);
    return p;
}

double band_power(const std::vector<double>& power, std::size_t fft_size, double rate, double lo_hz, double hi_hz) {
    const double bin = rate / double(fft_size);
    const std::size_t a = static_cast<std::size_t>(std::ceil(lo_hz / bin));
    const std::size_t b = std::min(power.size(), static_cast<std::size_t>(std::ceil(hi_hz / bin)));
    double s = 0.0;
    for (std::size_t k = a; k < b; ++k) s += power[k];
    return s;
}

double db10(double p) { return 10.0 * std::log10(p > 1e-30 ? p : 1e-30); }

std::vector<double> fine_bands_db(const std::vector<double>& power, std::size_t fft_size, double rate,
                                  double low_hz, int bands) {
    const double bin = rate / double(fft_size);
    std::vector<double> out(static_cast<std::size_t>(bands));
    for (int k = 0; k < bands; ++k) {
        const double lo = low_hz * std::pow(2.0, k / 12.0), hi = low_hz * std::pow(2.0, (k + 1) / 12.0);
        const std::size_t a = static_cast<std::size_t>(std::ceil(lo / bin));
        const std::size_t b = std::min(power.size(), static_cast<std::size_t>(std::ceil(hi / bin)));
        double p = 0.0;
        if (b > a) {
            for (std::size_t i = a; i < b; ++i) p += power[i];
            p /= double(b - a);
        } else {
            const double pos = 0.5 * (lo + hi) / bin;
            const std::size_t i = std::min(static_cast<std::size_t>(pos), power.size() - 2);
            const double f = pos - double(i);
            p = power[i] * (1.0 - f) + power[i + 1] * f;
        }
        out[static_cast<std::size_t>(k)] = db10(p);
    }
    return out;
}

}  // namespace sonora::analyze::drum
