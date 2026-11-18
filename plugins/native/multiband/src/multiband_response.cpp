// SPDX-License-Identifier: GPL-3.0-or-later
//
// The multiband compressor's response as the editor draws it (ADR-0272,
// slice D): the magnitude of the whole processor and of one band, at every
// band below its threshold (no reduction), so what shows is the crossovers
// and what the bands' make-up, solo and bypass do to the tone. A pure
// function of a copy of the parameter values.
//
// Minimum-phase mode. The bands are a cascade of Linkwitz-Riley fourth-order
// crossovers (crossover.h): band k is the high legs of the crossovers below
// it, its own low leg, and the all-pass of every crossover above it. A leg
// is the square of a second-order Butterworth section; the digital section is
// the analog one at the prewarped frequency ratio tan(pi f / fs) / tan(pi fc / fs)
// (the bilinear transform prewarped at the crossover, exactly what the
// processor's trapezoidal state-variable filters implement), so the curve
// holds up to Nyquist with no cramping error of its own. The bands' complex
// responses are summed with their gains, which is what the processor does.
//
// Linear-phase mode. Band k is LP(k) - LP(k - 1) of the very Kaiser-windowed
// sinc kernels the processor builds (linear_phase_lowpass, the same taps and
// beta), all of one delay, so the zero-phase amplitudes add as real numbers.
//
// The gain of a band is its make-up (plus the auto make-up, which is a
// function of the static curve at 0 dBFS), or unity when the band is
// bypassed; a soloed band keeps its weight and the rest fall to zero.
#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/crossover.h"
#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/native/multiband.h"

namespace sonora::native {

namespace {

using namespace multiband;
using Cx = std::complex<double>;

constexpr std::uint32_t kMaxPoints = 128;
constexpr double kSqrt2 = 1.41421356237309504880;

struct Layout {
    std::uint32_t bands = 4;
    bool linear = false;
    double hz[kMaxBands - 1] = {};
    double gain[kMaxBands] = {};  // linear, solo and bypass included
};

Layout layout_of(const ParamSnapshot& p, double fs) noexcept {
    Layout l;
    l.bands = p.get(kBands, 1.0f) >= 0.5f ? 4u : 3u;
    l.linear = p.get(kPhase, 0.0f) >= 0.5f;
    const double raw[kMaxBands - 1] = {p.get(kX1, 150.0f), p.get(kX2, 1000.0f), p.get(kX3, 5000.0f)};
    for (std::uint32_t i = 0; i + 1 < l.bands; ++i) l.hz[i] = raw[i];
    dsp::order_crossovers(l.hz, l.bands - 1, fs);
    const double knee = p.get(kKnee, 6.0f);
    const double auto_on = p.get(kAutoMakeup, 0.0f) >= 0.5f ? 1.0 : 0.0;
    double any_solo = 0.0;
    for (std::uint32_t b = 0; b < l.bands; ++b) any_solo = std::fmax(any_solo, p.get(band_param(b, kSolo), 0.0f) >= 0.5f ? 1.0 : 0.0);
    for (std::uint32_t b = 0; b < l.bands; ++b) {
        const double thr = p.get(band_param(b, kThreshold), -18.0f);
        const double ratio = std::fmax(1.0, p.get(band_param(b, kRatio), 2.0f));
        const double solo = p.get(band_param(b, kSolo), 0.0f) >= 0.5f ? 1.0 : 0.0;
        const double byp = p.get(band_param(b, kBandBypass), 0.0f) >= 0.5f ? 1.0 : 0.0;
        // multiband.cpp: Giannoulis et al.'s make-up for a 0 dBFS input, halved.
        const double auto_db = auto_on * -0.5 * dsp::compressor_curve_db(0.0, thr, ratio, knee);
        const double gc = dsp::db_to_gain(p.get(band_param(b, kMakeup), 0.0f) + auto_db);
        const double g = gc + byp * (1.0 - gc);
        l.gain[b] = g * (1.0 - any_solo + any_solo * solo);
    }
    return l;
}

// One Butterworth section's legs at normalised radian frequency w (s = jw).
struct Section {
    Cx lp, hp, ap;
};
Section section(double w) noexcept {
    const Cx s(0.0, w);
    const Cx d = s * s + kSqrt2 * s + 1.0;
    // The all-pass the processor runs the earlier bands through: x - 2 k BP.
    return {1.0 / d, s * s / d, (s * s - kSqrt2 * s + 1.0) / d};
}

Cx lr4_lp(const Section& x) noexcept { return x.lp * x.lp; }
Cx lr4_hp(const Section& x) noexcept { return x.hp * x.hp; }
Cx lr4_ap(const Section& x) noexcept { return x.ap; }

// Band `b`'s complex response at `f`, minimum phase, unit gain.
Cx min_phase_band(const Layout& l, std::uint32_t b, double f, double fs) noexcept {
    const std::uint32_t nx = l.bands - 1;
    const double gf = std::tan(dsp::kPi * std::fmin(f, 0.4999 * fs) / fs);
    Cx h(1.0, 0.0);
    for (std::uint32_t j = 0; j < nx; ++j) {
        const Section x = section(gf / std::tan(dsp::kPi * l.hz[j] / fs));
        if (j < b) h *= lr4_hp(x);
        else if (j == b) h *= lr4_lp(x);
        else h *= lr4_ap(x);
    }
    return h;
}

// The processor's own kernels (same taps, same window), as zero-phase
// amplitudes at each frequency: lp[j][i], then the bands as differences.
void linear_phase_lowpasses(const Layout& l, double fs, const float* hz, std::uint32_t n,
                            double lp[kMaxBands - 1][kMaxPoints]) noexcept {
    const std::uint32_t taps = fir_taps(fs);
    const std::uint32_t centre = (taps - 1) / 2;
    double h[kMaxFirTaps];
    for (std::uint32_t j = 0; j + 1 < l.bands; ++j) {
        dsp::linear_phase_lowpass(h, taps, l.hz[j], fs, kKaiserBeta);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double w = 2.0 * dsp::kPi * double(hz[i]) / fs;
            const double c1 = std::cos(w);
            // Chebyshev recurrence for cos(m w), so the sum costs no trig.
            double cm2 = 1.0, cm1 = c1;
            double a = h[centre] + 2.0 * h[centre + 1] * c1;
            for (std::uint32_t m = 2; m <= centre; ++m) {
                const double c = 2.0 * c1 * cm1 - cm2;
                a += 2.0 * h[centre + m] * c;
                cm2 = cm1;
                cm1 = c;
            }
            lp[j][i] = a;
        }
    }
}

double to_db(double mag) noexcept { return mag > 1e-6 ? 20.0 * std::log10(mag) : -120.0; }

class MultibandResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    std::uint32_t bands(const ParamSnapshot& p) const noexcept override {
        return p.get(kBands, 1.0f) >= 0.5f ? 4u : 3u;
    }

    void frequency(const ParamSnapshot& p, double fs, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const Layout l = layout_of(p, fs);
        const std::uint32_t m = n < kMaxPoints ? n : kMaxPoints;
        for (std::uint32_t i = m; i < n; ++i) db[i] = 0.0f;
        const double out = dsp::db_to_gain(p.get(kOutGain, 0.0f));
        const bool one = band >= 0 && static_cast<std::uint32_t>(band) < l.bands;
        if (l.linear) {
            double lp[kMaxBands - 1][kMaxPoints];
            linear_phase_lowpasses(l, fs, hz, m, lp);
            for (std::uint32_t i = 0; i < m; ++i) {
                double sum = 0.0, prev = 0.0;
                for (std::uint32_t b = 0; b < l.bands; ++b) {
                    const double cur = b + 1 < l.bands ? lp[b][i] : 1.0;
                    if (!one || static_cast<std::uint32_t>(band) == b) sum += l.gain[b] * (cur - prev);
                    prev = cur;
                }
                db[i] = static_cast<float>(to_db(std::fabs(sum) * out));
            }
            return;
        }
        for (std::uint32_t i = 0; i < m; ++i) {
            Cx sum(0.0, 0.0);
            for (std::uint32_t b = 0; b < l.bands; ++b) {
                if (!one || static_cast<std::uint32_t>(band) == b) sum += l.gain[b] * min_phase_band(l, b, hz[i], fs);
            }
            db[i] = static_cast<float>(to_db(std::abs(sum) * out));
        }
    }
};

const MultibandResponse kModel;

}  // namespace

const ResponseModel* multiband_response() noexcept { return &kModel; }

}  // namespace sonora::native
