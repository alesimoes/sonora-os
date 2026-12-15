// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_metrics.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"
#include "sonora/dsp/loudness.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

constexpr std::uint32_t kFft = 4096;
constexpr std::uint32_t kHop = 2048;
constexpr double kPi = 3.14159265358979323846;
constexpr double kFloor = 1e-14;  // below -140 dBFS^2: a side channel that is not there
constexpr double kBaselineOct = 1.0;
constexpr double kNarrowOct = 1.0 / 6.0;

struct Welch {
    std::vector<double> mid, side;  // mean power per one-sided bin (Parseval-scaled)
};

double db(double p) { return 10.0 * std::log10(std::max(p, kFloor)); }

bool welch(const StereoBuffer& in, Welch& w) {
    dsp::RealFft fft;
    if (!fft.prepare(kFft)) return false;
    std::vector<double> win(kFft);
    double wsq = 0.0;
    for (std::uint32_t i = 0; i < kFft; ++i) {
        win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kFft));  // periodic Hann
        wsq += win[i] * win[i];
    }
    const double c = 1.0 / (double(kFft) * wsq);  // sum of one-sided doubled bins == mean square
    const std::size_t bins = kFft / 2 + 1;
    w.mid.assign(bins, 0.0);
    w.side.assign(bins, 0.0);
    std::vector<double> xm(kFft), xs(kFft);
    std::vector<std::complex<double>> X(bins);
    std::size_t frames = 0;
    for (std::size_t pos = 0; pos + kFft <= in.frames(); pos += kHop, ++frames) {
        for (std::uint32_t i = 0; i < kFft; ++i) {
            const double l = in.l[pos + i], r = in.r[pos + i];
            xm[i] = win[i] * 0.5 * (l + r);
            xs[i] = win[i] * 0.5 * (l - r);
        }
        fft.forward(xm.data(), X.data());
        for (std::size_t k = 0; k < bins; ++k) w.mid[k] += std::norm(X[k]) * c * ((k == 0 || k == kFft / 2) ? 1.0 : 2.0);
        fft.forward(xs.data(), X.data());
        for (std::size_t k = 0; k < bins; ++k) w.side[k] += std::norm(X[k]) * c * ((k == 0 || k == kFft / 2) ? 1.0 : 2.0);
    }
    if (frames == 0) return false;
    for (auto& v : w.mid) v /= double(frames);
    for (auto& v : w.side) v /= double(frames);
    return true;
}

double bin_hz() { return kRate / double(kFft); }

// Power summed over [lo, hi) Hz.
double band_power(const std::vector<double>& p, double lo, double hi) {
    double s = 0.0;
    for (std::size_t k = 0; k < p.size(); ++k) {
        const double f = double(k) * bin_hz();
        if (f >= lo && f < hi) s += p[k];
    }
    return s;
}

// Both channels together (L plus R mean squares), the sum BS.1770 weighs.
double both(const Welch& w, double lo, double hi) { return 2.0 * (band_power(w.mid, lo, hi) + band_power(w.side, lo, hi)); }

bool integrated_lufs(const StereoBuffer& in, double& lufs) {
    dsp::LoudnessMeter meter;
    if (!meter.prepare(in.rate, 2, nullptr, false)) return false;
    constexpr std::size_t block = 4096;
    for (std::size_t pos = 0; pos < in.frames(); pos += block) {
        const std::uint32_t n = static_cast<std::uint32_t>(std::min(block, in.frames() - pos));
        const float* ch[2] = {in.l.data() + pos, in.r.data() + pos};
        meter.process(ch, n);
    }
    lufs = meter.integrated_lufs();
    return lufs > dsp::LoudnessMeter::kFloorLufs + 1.0;
}

// Prefix sums of mean power, so a smoothed value is two lookups.
struct Smoother {
    std::vector<double> cum;
    explicit Smoother(const Welch& w) : cum(w.mid.size() + 1, 0.0) {
        for (std::size_t k = 0; k < w.mid.size(); ++k) cum[k + 1] = cum[k] + w.mid[k] + w.side[k];
    }
    double mean(double centre_hz, double width_oct) const {
        const double half = std::pow(2.0, width_oct / 2.0);
        const std::size_t a = static_cast<std::size_t>(std::max(0.0, std::floor(centre_hz / half / bin_hz())));
        const std::size_t b = std::min(cum.size() - 1, static_cast<std::size_t>(std::ceil(centre_hz * half / bin_hz())) + 1);
        if (b <= a) return kFloor;
        return (cum[b] - cum[a]) / double(b - a);
    }
};

void probe(const Welch& w, SignalMeasure& out) {
    const Smoother s(w);
    out.prominence_db.resize(kProbePoints);
    out.max_prominence_db = -1e9;
    out.resonance_db = -1e9;
    for (std::size_t i = 0; i < kProbePoints; ++i) {
        const double f = probe_hz(i);
        const double p = db(s.mean(f, kNarrowOct)) - db(s.mean(f, kBaselineOct));
        out.prominence_db[i] = p;
        out.max_prominence_db = std::max(out.max_prominence_db, p);
        if (f >= 2500.0 && f <= 4500.0 && p > out.resonance_db) {
            out.resonance_db = p;
            out.resonance_hz = f;
        }
    }
}

double crest_db(const StereoBuffer& in) {
    double peak = 0.0, sq = 0.0;
    for (std::size_t i = 0; i < in.frames(); ++i) {
        peak = std::max({peak, std::fabs(double(in.l[i])), std::fabs(double(in.r[i]))});
        sq += double(in.l[i]) * in.l[i] + double(in.r[i]) * in.r[i];
    }
    const double rms = std::sqrt(sq / (2.0 * double(in.frames())));
    return 20.0 * std::log10(std::max(peak, 1e-9) / std::max(rms, 1e-9));
}

}  // namespace

double probe_hz(std::size_t i) {
    return kProbeLowHz * std::pow(kProbeHighHz / kProbeLowHz, double(i) / double(kProbePoints - 1));
}

bool measure_signal(const StereoBuffer& in, SignalMeasure& out, std::string& error) {
    if (in.l.size() != in.r.size() || double(in.frames()) < kMinMeasureFrames) {
        error = "guitar rebuild: the audio is too short to measure (needs at least 16384 frames)";
        return false;
    }
    for (std::size_t i = 0; i < in.frames(); ++i)
        if (!std::isfinite(in.l[i]) || !std::isfinite(in.r[i])) {
            error = "guitar rebuild: the audio holds a value that is not a number";
            return false;
        }
    if (!integrated_lufs(in, out.lufs)) {
        error = "guitar rebuild: the audio is silent";
        return false;
    }
    Welch w;
    if (!welch(in, w)) {
        error = "guitar rebuild: could not set up the spectrum";
        return false;
    }
    const double ref_db = out.lufs + 0.691;  // the K-weighted mean square the LUFS value stands for
    for (std::size_t r = 0; r < api::kRebuildRegionCount; ++r) {
        const auto region = static_cast<api::RebuildRegion>(r);
        const double lo = api::rebuild_region_low_hz(region), hi = api::rebuild_region_high_hz(region);
        out.m.band_db[r] = db(both(w, lo, hi)) - ref_db;
        out.m.side_db[r] = db(band_power(w.side, lo, hi)) - db(band_power(w.mid, lo, hi));
    }
    out.m.mud_index_db = db(both(w, 200.0, 500.0)) - db(both(w, 1000.0, 4000.0));
    out.m.crest_db = crest_db(in);
    // ADR-0379 §3 / plan §5: 20 Hz to the low-mono limit; mid and side power give the
    // L/R correlation without a cross spectrum: (M - S) / (M + S).
    const double pm = band_power(w.mid, 40.0, kLowMonoHz), ps = band_power(w.side, 40.0, kLowMonoHz);
    out.low_mono_correlation = (pm + ps) > 1e-18 ? (pm - ps) / (pm + ps) : 1.0;
    probe(w, out);
    const double fizz_ratio = db(both(w, 5000.0, 9000.0)) - db(both(w, 1200.0, 3500.0));
    out.m.harsh_index_db = out.max_prominence_db + fizz_ratio;
    return true;
}

}  // namespace sonora::analyze::guitar_rebuild
