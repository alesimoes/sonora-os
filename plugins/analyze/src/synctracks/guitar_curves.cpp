// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/guitar_curves.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLogGain = 1000.0;          // design 4.1, the same log as the flux
constexpr double kSilentRms = 3e-5;
constexpr double kMemorySeconds = 0.040;     // 3.1: J = 40 ms
constexpr double kBandLowHz = 2000.0, kBandHighHz = 8000.0;  // 3.2
constexpr double kChromaRate = 12000.0;      // 3.4: 1024 points at about 11.7 Hz a bin
constexpr int kChromaWindow = 1024, kChromaHop = 64;
constexpr double kChromaLowHz = 70.0, kChromaHighHz = 2100.0;
// The profiles compared sit 50 to 150 ms each side: the 85 ms chroma window
// reaches 43 ms from its centre, so neither side hears the other chord.
constexpr double kChromaNear = 0.050, kChromaFar = 0.150;

std::vector<double> hann(int n, double& sum) {
    std::vector<double> w(static_cast<std::size_t>(n));
    sum = 0.0;
    for (int i = 0; i < n; ++i) sum += w[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);
    return w;
}

// x decimated by `d` after a Hann-windowed sinc low-pass at 0.42 of the new rate.
std::vector<float> decimate(const std::vector<float>& x, int d) {
    if (d <= 1) return x;
    const int taps = 16 * d + 1, mid = taps / 2;
    const double fc = 0.42 / d;
    std::vector<double> h(static_cast<std::size_t>(taps));
    double hs = 0.0;
    for (int i = 0; i < taps; ++i) {
        const double m = i - mid;
        const double s = m == 0 ? 2.0 * fc : std::sin(2.0 * kPi * fc * m) / (kPi * m);
        hs += h[std::size_t(i)] = s * (0.5 - 0.5 * std::cos(2.0 * kPi * (i + 1) / (taps + 1)));
    }
    std::vector<float> y(x.size() / std::size_t(d));
    for (std::size_t j = 0; j < y.size(); ++j) {
        const std::int64_t c = std::int64_t(j) * d;
        double s = 0.0;
        for (int i = 0; i < taps; ++i) {
            const std::int64_t k = c + i - mid;
            if (k >= 0 && k < std::int64_t(x.size())) s += h[std::size_t(i)] * x[std::size_t(k)];
        }
        y[j] = float(s / hs);
    }
    return y;
}

struct ChromaFrames {
    std::vector<double> profile;  // 12 per frame
    std::vector<double> energy;
    std::size_t frames = 0;
};

bool add_chroma(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel, ChromaFrames& cf, int& dec) {
    dec = std::max(1, int(std::lround(rate / kChromaRate)));
    const std::vector<float> y = decimate(x, dec);
    const double fs = rate / dec;
    if (y.size() < std::size_t(kChromaWindow)) return true;
    const std::size_t frames = (y.size() - kChromaWindow) / kChromaHop + 1;
    if (cf.frames == 0) {
        cf.frames = frames;
        cf.profile.assign(frames * 12, 0.0);
        cf.energy.assign(frames, 0.0);
    }
    dsp::RealFft fft;
    if (!fft.prepare(std::uint32_t(kChromaWindow))) return true;
    double wsum = 0.0;
    const std::vector<double> w = hann(kChromaWindow, wsum);
    std::vector<int> pc(kChromaWindow / 2 + 1, -1);
    for (int b = 1; b <= kChromaWindow / 2; ++b) {
        const double f = b * fs / kChromaWindow;
        if (f < kChromaLowHz || f > kChromaHighHz) continue;
        const long p = std::lround(12.0 * std::log2(f / 440.0)) + 69;
        pc[std::size_t(b)] = int(((p % 12) + 12) % 12);
    }
    std::vector<double> frame(kChromaWindow);
    std::vector<std::complex<double>> spec(kChromaWindow / 2 + 1);
    for (std::size_t t = 0; t < std::min(frames, cf.frames); ++t) {
        if ((t & 1023u) == 0 && cancel && cancel->load()) return false;
        for (int i = 0; i < kChromaWindow; ++i) frame[std::size_t(i)] = y[t * kChromaHop + std::size_t(i)] * w[std::size_t(i)];
        fft.forward(frame.data(), spec.data());
        for (int b = 1; b <= kChromaWindow / 2; ++b) {
            if (pc[std::size_t(b)] < 0) continue;
            const double m = std::abs(spec[std::size_t(b)]) / wsum;
            cf.profile[t * 12 + std::size_t(pc[std::size_t(b)])] += m;
            cf.energy[t] += m * m;
        }
    }
    return true;
}

// 1 - cos between the mean profiles 50..150 ms after and before each frame.
void chroma_change(const ChromaFrames& cf, double rate, int dec, GuitarCurves& out) {
    const std::size_t n = cf.frames;
    out.change.assign(n, 0.0f);
    out.change_at.resize(n);
    const double fr = rate / dec / kChromaHop;
    for (std::size_t t = 0; t < n; ++t) out.change_at[t] = (double(t) * kChromaHop + kChromaWindow / 2.0) * dec;
    std::vector<double> cum((n + 1) * 13, 0.0);
    for (std::size_t t = 0; t < n; ++t) {
        double norm = 0.0;
        for (int k = 0; k < 12; ++k) norm += cf.profile[t * 12 + std::size_t(k)] * cf.profile[t * 12 + std::size_t(k)];
        norm = std::sqrt(norm);
        for (int k = 0; k < 12; ++k)
            cum[(t + 1) * 13 + std::size_t(k)] =
                cum[t * 13 + std::size_t(k)] + (norm > 0.0 ? cf.profile[t * 12 + std::size_t(k)] / norm : 0.0);
        cum[(t + 1) * 13 + 12] = cum[t * 13 + 12] + cf.energy[t];
    }
    std::vector<double> e(cf.energy);
    std::nth_element(e.begin(), e.begin() + std::ptrdiff_t(e.size() * 95 / 100), e.end());
    const double floor = 1e-4 * e[e.size() * 95 / 100];
    const std::size_t near = std::size_t(std::lround(kChromaNear * fr)), far = std::size_t(std::lround(kChromaFar * fr));
    for (std::size_t t = far; t + far + 1 < n; ++t) {
        const std::size_t b0 = t - far, b1 = t - near, a0 = t + near, a1 = t + far;
        const double eb = (cum[b1 * 13 + 12] - cum[b0 * 13 + 12]) / double(b1 - b0);
        const double ea = (cum[a1 * 13 + 12] - cum[a0 * 13 + 12]) / double(a1 - a0);
        if (eb < floor || ea < floor) continue;  // an entrance or an exit, not a change
        double dot = 0.0, nb = 0.0, na = 0.0;
        for (int k = 0; k < 12; ++k) {
            const double vb = cum[b1 * 13 + std::size_t(k)] - cum[b0 * 13 + std::size_t(k)];
            const double va = cum[a1 * 13 + std::size_t(k)] - cum[a0 * 13 + std::size_t(k)];
            dot += vb * va, nb += vb * vb, na += va * va;
        }
        if (nb > 0.0 && na > 0.0) out.change[t] = float(1.0 - dot / std::sqrt(nb * na));
    }
}

}  // namespace

void ExcessFlux::prepare(std::size_t bins, int memory) {
    bins_ = bins;
    memory_ = std::max(1, memory);
    cap_ = memory_ + 1;
    n_ = 0;
    value_.assign(bins_ * std::size_t(cap_), 0.0);
    index_.assign(bins_ * std::size_t(cap_), 0);
    ring_.assign(bins_, Ring{});
    m_.assign(bins_, 0.0);
}

double ExcessFlux::push(const std::vector<double>& f) {
    double xf = 0.0;
    for (std::size_t k = 0; k < bins_; ++k) {
        m_[k] = std::max(f[k], std::max(k > 0 ? f[k - 1] : f[k], k + 1 < bins_ ? f[k + 1] : f[k]));
        Ring& r = ring_[k];
        double* v = &value_[k * std::size_t(cap_)];
        long long* ix = &index_[k * std::size_t(cap_)];
        while (r.size > 0 && ix[r.head] < n_ - memory_) r.head = (r.head + 1) % cap_, --r.size;
        if (n_ > 0) xf += std::max(0.0, f[k] - (r.size > 0 ? v[r.head] : 0.0));
    }
    for (std::size_t k = 0; k < bins_; ++k) {
        Ring& r = ring_[k];
        double* v = &value_[k * std::size_t(cap_)];
        long long* ix = &index_[k * std::size_t(cap_)];
        while (r.size > 0 && v[(r.head + r.size - 1) % cap_] <= m_[k]) --r.size;
        if (r.size == cap_) r.head = (r.head + 1) % cap_, --r.size;
        const int at = (r.head + r.size) % cap_;
        v[at] = m_[k];
        ix[at] = n_;
        ++r.size;
    }
    ++n_;
    return bins_ ? xf / double(bins_) : 0.0;
}

bool guitar_curves(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                   GuitarCurves& out) {
    out = GuitarCurves{};
    const FluxParams fp = flux_params(rate);
    const int N = fp.window, H = fp.hop, Nh = std::max(16, N / 4);
    std::size_t n = 0;
    for (const auto* m : members)
        if (m->size() >= std::size_t(N)) n = std::max(n, (m->size() - std::size_t(N)) / std::size_t(H) + 1);
    if (n == 0) return true;
    out.xf.assign(n, 0.0f);
    std::vector<double> band(n, 0.0), level(n, 0.0);
    dsp::RealFft fft, fft_hi;
    if (!fft.prepare(std::uint32_t(N)) || !fft_hi.prepare(std::uint32_t(Nh))) return true;
    double ws = 0.0, ws_hi = 0.0;
    const std::vector<double> w = hann(N, ws), w_hi = hann(Nh, ws_hi);
    std::vector<double> frame(static_cast<std::size_t>(N)), frame_hi(static_cast<std::size_t>(Nh)), cur(std::size_t(N / 2));
    std::vector<std::complex<double>> spec(std::size_t(N / 2) + 1), spec_hi(std::size_t(Nh / 2) + 1);
    const int b_lo = int(std::ceil(kBandLowHz * Nh / rate)), b_hi = std::min(Nh / 2, int(std::floor(kBandHighHz * Nh / rate)));
    const int memory = std::max(1, int(std::lround(kMemorySeconds * rate / H)));
    ChromaFrames cf;
    int dec = 1;
    for (const auto* mp : members) {
        const std::vector<float>& x = *mp;
        if (x.size() < std::size_t(N)) continue;
        ExcessFlux ex;
        ex.prepare(cur.size(), memory);
        const std::size_t frames = (x.size() - std::size_t(N)) / std::size_t(H) + 1;
        for (std::size_t t = 0; t < frames; ++t) {
            if ((t & 1023u) == 0 && cancel && cancel->load()) return false;
            const float* p = &x[t * std::size_t(H)];
            double e = 0.0;
            for (int i = 0; i < N; ++i) e += double(p[i]) * p[i];
            level[t] += e / N;
            const bool silent = std::sqrt(e / N) < kSilentRms;
            for (int i = 0; i < N; ++i) frame[std::size_t(i)] = p[i] * w[std::size_t(i)];
            fft.forward(frame.data(), spec.data());
            for (std::size_t k = 0; k < cur.size(); ++k) cur[k] = silent ? 0.0 : std::log1p(kLogGain * std::abs(spec[k + 1]) / ws);
            out.xf[t] += float(ex.push(cur));
            const float* q = p + (N - Nh) / 2;
            for (int i = 0; i < Nh; ++i) frame_hi[std::size_t(i)] = q[i] * w_hi[std::size_t(i)];
            fft_hi.forward(frame_hi.data(), spec_hi.data());
            for (int b = b_lo; b <= b_hi; ++b) band[t] += std::norm(spec_hi[std::size_t(b)]) / (ws_hi * ws_hi);
        }
        if (!add_chroma(x, rate, cancel, cf, dec)) return false;
    }
    out.band_db.resize(n);
    out.level_db.resize(n);
    for (std::size_t t = 0; t < n; ++t) {
        out.band_db[t] = float(10.0 * std::log10(1e-14 + band[t]));
        out.level_db[t] = float(10.0 * std::log10(1e-14 + level[t]));
    }
    if (cf.frames > 0) chroma_change(cf, rate, dec, out);
    return true;
}

// Revision 2 (sync-tracks-guitar.md 0.4, repair 2): only the chroma change;
// the excess flux and the high band are not computed.
bool chroma_curves(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                   GuitarCurves& out) {
    out = GuitarCurves{};
    ChromaFrames cf;
    int dec = 1;
    for (const auto* mp : members)
        if (!add_chroma(*mp, rate, cancel, cf, dec)) return false;
    if (cf.frames > 0) chroma_change(cf, rate, dec, out);
    return true;
}

}  // namespace sonora::analyze::synctracks
