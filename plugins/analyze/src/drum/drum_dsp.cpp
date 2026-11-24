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

// A single band-pass biquad of this width (Q clamped to 0.3) sits 20 dB down
// at a 60 Hz kick body, so the band is a high-pass and a low-pass in series,
// each flat (Butterworth) in its own pass band.
Biquad rbj_pass(double f, double rate, bool high) {
    const double w = 2.0 * kPi * f / rate, c = std::cos(w), al = std::sin(w) / (2.0 * 0.70710678118654752), a0 = 1.0 + al;
    const double b1 = high ? -(1.0 + c) : (1.0 - c);
    const double b0 = (high ? (1.0 + c) : (1.0 - c)) * 0.5;
    return {b0 / a0, b1 / a0, b0 / a0, -2.0 * c / a0, (1.0 - al) / a0};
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
    const Biquad hp = rbj_pass(lo_hz, rate, true), lp = rbj_pass(hi_hz, rate, false);
    std::vector<double> y(x.begin(), x.end());
    for (int pass = 0; pass < 2; ++pass) {
        run(hp, y);
        run(lp, y);
        std::reverse(y.begin(), y.end());
    }
    return std::vector<float>(y.begin(), y.end());
}

std::vector<float> causal_highpass(const std::vector<float>& x, double hz, double rate) {
    const Biquad hp = rbj_pass(hz, rate, true);
    std::vector<double> y(x.begin(), x.end());
    run(hp, y);
    return std::vector<float>(y.begin(), y.end());
}

std::vector<double> hit_power_spectrum(const std::vector<float>& x, std::size_t begin, std::size_t len,
                                       double flat_ms, std::size_t fft_size, double rate, double fade_in_ms) {
    sonora::dsp::Fft fft;
    fft.prepare(static_cast<std::uint32_t>(fft_size));
    std::vector<std::complex<double>> buf(fft_size);
    len = std::min(len, fft_size);
    const std::size_t flat = std::min(len, static_cast<std::size_t>(flat_ms * 1e-3 * rate));
    const std::size_t ramp = static_cast<std::size_t>(fade_in_ms * 1e-3 * rate);
    for (std::size_t i = 0; i < len; ++i) {
        const double v = begin + i < x.size() ? double(x[begin + i]) : 0.0;
        double w = 1.0;
        if (i < ramp) w = 0.5 * (1.0 - std::cos(kPi * double(i) / double(ramp)));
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
