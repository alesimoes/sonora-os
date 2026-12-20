// SPDX-License-Identifier: GPL-3.0-or-later
#include "measure_spectrum.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::measure::detail {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Weight {
    int bin;
    double w;
};

// A bin covers [(k - 1/2), (k + 1/2)] df. Its power is shared between the
// grid bands it overlaps by the overlapping fraction, so a band narrower
// than a bin (20-30 Hz at 48 kHz / 16384) still gets its share and the sum
// over the grid stays equal to the power in 20 Hz - 16 kHz.
std::vector<std::vector<Weight>> band_map(double df, int bins) {
    std::vector<std::vector<Weight>> map(kGridBands);
    const double half_step = std::pow(2.0, 1.0 / 12.0);
    for (int i = 0; i < kGridBands; ++i) {
        const double c = grid_center_hz(i);
        const double lo = c / half_step, hi = c * half_step;
        const int k0 = std::max(0, static_cast<int>(std::floor(lo / df)) - 1);
        const int k1 = std::min(bins - 1, static_cast<int>(std::ceil(hi / df)) + 1);
        for (int k = k0; k <= k1; ++k) {
            const double a = std::max(lo, (k - 0.5) * df), b = std::min(hi, (k + 0.5) * df);
            if (b > a) map[i].push_back({k, (b - a) / df});
        }
    }
    return map;
}

int stereo_band_of(double hz) {
    for (std::size_t b = 0; b < kStereoBandCount; ++b)
        if (hz >= kStereoBands[b].lo_hz && hz < kStereoBands[b].hi_hz) return static_cast<int>(b);
    return -1;
}

struct Frame {
    int n;
    double df;
    std::vector<double> window;
    double window_power = 0.0;   // sum of w^2
    std::vector<std::vector<Weight>> map;
    std::vector<int> stereo_band;   // per bin, -1 outside every band or at DC
    dsp::RealFft fft;
    std::vector<double> xl, xr;
    std::vector<std::complex<double>> fl, fr;
};

bool make_frame(int n, int rate, Frame& f) {
    f.n = n;
    f.df = static_cast<double>(rate) / n;
    if (!f.fft.prepare(static_cast<std::uint32_t>(n))) return false;
    f.window.resize(n);
    for (int i = 0; i < n; ++i) {
        f.window[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);   // periodic Hann
        f.window_power += f.window[i] * f.window[i];
    }
    f.map = band_map(f.df, n / 2 + 1);
    f.stereo_band.assign(n / 2 + 1, -1);
    for (int k = 1; k <= n / 2; ++k) f.stereo_band[k] = stereo_band_of(k * f.df);
    f.xl.resize(n);
    f.xr.resize(n);
    f.fl.resize(n / 2 + 1);
    f.fr.resize(n / 2 + 1);
    return true;
}

void add_frame(const Segment& s, std::size_t at, Frame& f, SpectrumStats& acc) {
    for (int i = 0; i < f.n; ++i) {
        f.xl[i] = s.l[at + i] * f.window[i];
        f.xr[i] = s.r[at + i] * f.window[i];
    }
    f.fft.forward(f.xl.data(), f.fl.data());
    f.fft.forward(f.xr.data(), f.fr.data());
    const int bins = f.n / 2 + 1;
    // One-sided power so the bins sum to the mean square of the frame.
    const double scale = 1.0 / (static_cast<double>(f.n) * f.window_power);
    std::vector<double> p(bins);
    for (int k = 0; k < bins; ++k) {
        const double edge = (k == 0 || k == f.n / 2) ? 1.0 : 2.0;
        p[k] = 0.5 * (std::norm(f.fl[k]) + std::norm(f.fr[k])) * scale * edge;
        const int sb = f.stereo_band[k];
        if (sb < 0) continue;
        const std::complex<double> l = f.fl[k], r = f.fr[k];
        StereoSums& t = acc.stereo[sb];
        t.ll += std::norm(l);
        t.rr += std::norm(r);
        t.lr += (l * std::conj(r)).real();
        t.ss += std::norm(0.5 * (l - r));
        t.mm += std::norm(0.5 * (l + r));
    }
    for (int i = 0; i < kGridBands; ++i)
        for (const Weight& w : f.map[i]) acc.band_power[i] += p[w.bin] * w.w;
}

}  // namespace

bool compute_spectrum(const PreparedSignal& signal, SpectrumStats& out, std::string& error) {
    SpectrumStats acc;
    for (const Segment& s : signal.segments) {
        const int n = kWelchSize;
        // A shorter frame would measure the low bands with a few bins of a
        // 256-point window: a number that looks like a measurement and is
        // not. Refused, not shrunk.
        if (s.l.size() < static_cast<std::size_t>(n)) {
            error = "section: shorter than " + std::to_string(n) +
                    " frames (the spectrum needs a full frame, 0.34 s at 48 kHz)";
            return false;
        }
        Frame f;
        if (!make_frame(n, signal.sample_rate, f)) {
            error = "spectrum: cannot prepare the transform";
            return false;
        }
        for (std::size_t at = 0; at + n <= s.l.size(); at += n / 2) {
            add_frame(s, at, f, acc);
            ++acc.frames;
        }
    }
    if (acc.frames > 0) {
        const double inv = 1.0 / static_cast<double>(acc.frames);
        for (double& v : acc.band_power) v *= inv;
        for (StereoSums& t : acc.stereo) {
            t.ll *= inv; t.rr *= inv; t.lr *= inv; t.ss *= inv; t.mm *= inv;
        }
    }
    out = acc;
    return true;
}

}  // namespace sonora::analyze::measure::detail
