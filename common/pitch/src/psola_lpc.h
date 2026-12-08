// SPDX-License-Identifier: GPL-3.0-or-later
//
// Private to psola_render.cpp (ADR-0360 section 4): the linear-prediction
// half of the render (LP-PSOLA, the residual-domain form in Moulines and
// Charpentier 1990, section 4).
//
// Plain TD-PSOLA rebuilds the spectrum between the source's harmonics by
// adding grains whose harmonics carry different phases: across a narrow
// formant that sum cancels. Measured on the two-formant test vowel
// (tests/voice_synth.h) it moved single harmonics by 3 to 10 dB at +-100 and
// +-300 cents, more the higher the note. Here each pitch mark gets an
// all-pole model of the envelope (autocorrelation method, Levinson-Durbin;
// Makhoul, Proc. IEEE 63(4), 1975); the grains are cut from the prediction
// residual, which is close to one flat pulse a cycle, and the same model
// filters the overlap-added residual back. The envelope stays where the
// model put it whatever the new spacing of the pulses.
//
// The model must not resolve single harmonics, or the filter would ring at
// the old pitch: the order is low for the sample rate (16 poles cannot follow
// a harmonic series), the analysis window is four periods and every pole is
// widened by a share of the local f0 (a_k *= g^k). What the model leaves in
// the residual is carried as TD-PSOLA carries it, so a poor model costs
// accuracy, not sound.
//
// Measured on the test vowel (pYIN and find_pitch_marks before it, +-100 and
// +-300 cents, harmonics within 40 dB of the strongest, against the same
// voice sung at the target pitch), worst harmonic / RMS in dB:
//     f0 98: 0.9 / 0.4   130: 0.8 / 0.4   165: 1.2 / 0.7   220: 1.9 / 0.8
// with orders 12 and 20 and wider poles (0.45, 0.6 of f0) all worse at 220 Hz
// and below. From 330 Hz up the figure is 4 dB and more with every setting:
// two harmonics no longer say where a 90 Hz wide formant between them peaks.
//
// The formant ratio is the same filter on a stretched frequency axis: the
// model's power spectrum is read at w / ratio and fitted again.
// Offline: allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sonora::pitch::psola {

constexpr int kLpcOrder = 16;
struct LpcConfig {
    int order = kLpcOrder;
    // The analysis window's half-width in local periods, and its bounds.
    double window_periods = 2.0;
    double window_min_seconds = 0.004;
    double window_max_seconds = 0.02;
    // Every pole is at least this share of the local f0 wide.
    double bandwidth_per_f0 = 0.3;
};
// White-noise floor on the autocorrelation: the model stops 70 dB down.
constexpr double kLpcFloor = 1e-7;
constexpr int kWarpPoints = 1024;

// residual[t] = x[t] + sum a[k] x[t - 1 - k]; the inverse runs the same sum
// on its own output. `gain` scales the excitation on the way back (1 unless
// the filter was warped).
struct Predictor {
    double a[kLpcOrder] = {};
    double gain = 1.0;
};

// Levinson-Durbin on r[0 .. order]. Returns the prediction error power
// against r[0] = 1; a silent or broken frame gives the identity filter.
inline double levinson(const double* r, int order, Predictor& out) {
    out = Predictor{};
    if (!(r[0] > 1e-30)) return 1.0;
    double a[kLpcOrder + 1] = {1.0};
    double error = r[0];
    for (int m = 1; m <= order; ++m) {
        double acc = r[m];
        for (int k = 1; k < m; ++k) acc += a[k] * r[m - k];
        const double reflect = -acc / error;
        // Past 1 the autocorrelation is no longer positive definite in
        // floating point: keep the stable model found so far.
        if (!(std::fabs(reflect) < 1.0)) break;
        double next[kLpcOrder + 1];
        for (int k = 1; k < m; ++k) next[k] = a[k] + reflect * a[m - k];
        for (int k = 1; k < m; ++k) a[k] = next[k];
        a[m] = reflect;
        error *= 1.0 - reflect * reflect;
    }
    for (int k = 0; k < kLpcOrder; ++k) out.a[k] = a[k + 1];
    return error / r[0];
}

// The model of x under a Hann window of `half` samples each side of `centre`,
// its poles widened to `min_bandwidth` (a fraction of the sample rate).
inline Predictor analyse(const std::vector<float>& x, double centre, double half, double min_bandwidth,
                         int order) {
    const long lo = std::max(0L, long(std::ceil(centre - half)));
    const long hi = std::min(long(x.size()) - 1, long(std::floor(centre + half)));
    Predictor p;
    if (hi - lo < 2 * order) return p;
    std::vector<double> w(std::size_t(hi - lo + 1));
    for (long i = lo; i <= hi; ++i) {
        w[std::size_t(i - lo)] = double(x[std::size_t(i)]) * (0.5 + 0.5 * std::cos(3.14159265358979323846 * (double(i) - centre) / half));
    }
    double r[kLpcOrder + 1] = {};
    for (int lag = 0; lag <= order; ++lag) {
        double sum = 0.0;
        for (std::size_t i = std::size_t(lag); i < w.size(); ++i) sum += w[i] * w[i - std::size_t(lag)];
        r[lag] = sum;
    }
    r[0] *= 1.0 + kLpcFloor;
    levinson(r, order, p);
    const double g = std::exp(-3.14159265358979323846 * min_bandwidth);
    double scale = g;
    for (int k = 0; k < kLpcOrder; ++k) {
        p.a[k] *= scale;
        scale *= g;
    }
    return p;
}

// The model whose envelope is `p`'s with every frequency multiplied by
// `formant`: 1 / |A|^2 read at w / formant (held past Nyquist), turned back
// into an autocorrelation and fitted. The gain keeps the envelope's height.
inline Predictor warp(const Predictor& p, double formant, int order) {
    constexpr double kPi = 3.14159265358979323846;
    double r[kLpcOrder + 1] = {};
    for (int m = 0; m < kWarpPoints; ++m) {
        const double w = kPi * (double(m) + 0.5) / kWarpPoints;
        const double ws = std::min(kPi, w / formant);
        // A(e^{jws}) by rotating a unit phasor one sample at a time.
        const double cr = std::cos(ws), ci = -std::sin(ws);
        double zr = cr, zi = ci, re = 1.0, im = 0.0;
        for (int k = 0; k < kLpcOrder; ++k) {
            re += p.a[k] * zr;
            im += p.a[k] * zi;
            const double t = zr * cr - zi * ci;
            zi = zr * ci + zi * cr;
            zr = t;
        }
        const double power = 1.0 / std::max(re * re + im * im, 1e-12);
        const double c1 = std::cos(w), s1 = std::sin(w);
        double c = 1.0, s = 0.0;
        for (int lag = 0; lag <= kLpcOrder; ++lag) {
            r[lag] += power * c;
            const double t = c * c1 - s * s1;
            s = s * c1 + c * s1;
            c = t;
        }
    }
    const double total = r[0] / kWarpPoints;
    Predictor out;
    const double error = levinson(r, order, out);
    out.gain = std::sqrt(std::max(error * total, 0.0));
    return out;
}

}  // namespace sonora::pitch::psola
