// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/onsets.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLogGain = 1000.0;
constexpr double kMeanSeconds = 0.15;  // each side of the local mean
constexpr double kPeakSeconds = 0.03;  // a peak is the largest within this: a flam is one event
constexpr float kPeakFloor = 0.2f;
// Below this full-scale RMS over a window the input counts as silent, so
// noise at -90 dBFS never becomes onsets.
constexpr double kSilentRms = 3e-5;

// The flux less its local mean, rectified, over the mean of its top 5 %.
bool normalise(const std::vector<float>& f, double frame_rate, std::vector<float>& o) {
    const std::size_t n = f.size();
    o.assign(n, 0.0f);
    if (n < 3) return false;
    const std::size_t half = std::max<std::size_t>(2, std::size_t(kMeanSeconds * frame_rate));
    std::vector<double> cum(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) cum[i + 1] = cum[i] + f[i];
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t a = i > half ? i - half : 0, b = std::min(n, i + half + 1);
        o[i] = static_cast<float>(std::max(0.0, f[i] - (cum[b] - cum[a]) / double(b - a)));
    }
    std::vector<float> sorted(o);
    const std::size_t top = std::max<std::size_t>(1, n / 20);
    std::nth_element(sorted.begin(), sorted.end() - std::ptrdiff_t(top), sorted.end());
    double floor_scale = 0.0;
    for (std::size_t i = n - top; i < n; ++i) floor_scale += sorted[i];
    floor_scale /= double(top);
    // A sparse part (one note a beat) has fewer onset frames than the top
    // 5 %, which then measures its noise; 30 % of the loudest onset within
    // 2 s keeps that noise below the peak floor. Blocks of 1 s keep it linear.
    const std::size_t block = std::max<std::size_t>(1, std::size_t(frame_rate));
    const std::size_t blocks = (n + block - 1) / block;
    std::vector<float> bmax(blocks, 0.0f);
    for (std::size_t i = 0; i < n; ++i) bmax[i / block] = std::max(bmax[i / block], o[i]);
    std::vector<float> scale(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t b = i / block;
        float m = 0.0f;
        for (std::size_t k = b > 2 ? b - 2 : 0; k <= std::min(blocks - 1, b + 2); ++k) m = std::max(m, bmax[k]);
        scale[i] = static_cast<float>(std::max(floor_scale, 0.3 * m));
    }
    if (!(floor_scale > 1e-6)) return false;
    for (std::size_t i = 0; i < n; ++i) o[i] = static_cast<float>(std::min(4.0, double(o[i]) / double(scale[i])));
    return true;
}

float median_abs_gate(const std::vector<float>& o) {
    std::vector<float> tmp(o);
    std::nth_element(tmp.begin(), tmp.begin() + std::ptrdiff_t(tmp.size() / 2), tmp.end());
    const float med = tmp[tmp.size() / 2];
    for (float& v : tmp) v = std::fabs(v - med);
    std::nth_element(tmp.begin(), tmp.begin() + std::ptrdiff_t(tmp.size() / 2), tmp.end());
    return std::max(kPeakFloor, med + 8.0f * tmp[tmp.size() / 2]);
}

// One member's view of an onset, from a 2 ms RMS envelope (4.3).
struct Shape {
    bool shows = false;
    bool transient = false;
    double e_max = 0.0;
    double start = 0.0, end = 0.0, t_max = 0.0;
};

Shape member_shape(const std::vector<float>& x, double rate, double peak) {
    Shape s;
    const auto ms = [&](double m) { return rate * m / 1000.0; };
    const std::int64_t n = std::int64_t(x.size());
    const std::int64_t hop = std::max<std::int64_t>(1, std::llround(rate / 3000.0));  // 16 frames at 48 kHz
    const std::int64_t half = std::max<std::int64_t>(1, std::llround(ms(1.0)));     // 2 ms window
    const std::int64_t from = std::int64_t(std::floor(peak - ms(30.0)));
    const std::int64_t to = std::int64_t(std::ceil(peak + ms(50.0)));
    std::vector<double> at, e;
    for (std::int64_t c = from; c <= to; c += hop) {
        double sum = 0.0;
        for (std::int64_t i = c - half; i < c + half; ++i)
            if (i >= 0 && i < n) sum += double(x[std::size_t(i)]) * x[std::size_t(i)];
        at.push_back(double(c));
        e.push_back(std::sqrt(sum / double(2 * half)));
    }
    std::vector<double> pre;
    std::size_t imax = e.size();
    for (std::size_t k = 0; k < e.size(); ++k) {
        if (at[k] >= peak - ms(30.0) && at[k] <= peak - ms(10.0)) pre.push_back(e[k]);
        if (at[k] >= peak - ms(5.0) && at[k] <= peak + ms(30.0) && (imax == e.size() || e[k] > e[imax])) imax = k;
    }
    if (imax == e.size()) return s;
    double e_pre = 0.0;
    if (!pre.empty()) {
        std::nth_element(pre.begin(), pre.begin() + std::ptrdiff_t(pre.size() / 2), pre.end());
        e_pre = pre[pre.size() / 2];
    }
    s.e_max = e[imax];
    s.t_max = at[imax];
    s.shows = s.e_max > 1e-5 && s.e_max >= 1.25 * e_pre;
    s.transient = s.e_max >= 2.8 * e_pre && s.e_max > 1e-5;
    if (!s.transient) {
        s.start = peak - ms(5.0);
        s.end = peak + ms(5.0);
        return s;
    }
    const double thr = e_pre + 0.1 * (s.e_max - e_pre);
    s.start = std::max(peak - ms(15.0), at.front());
    for (std::size_t k = imax; k-- > 0;) {
        if (at[k] < peak - ms(15.0)) break;
        if (e[k] < thr) {
            s.start = at[k];
            break;
        }
    }
    // Never after the peak: the flux frame is named by its window's centre,
    // so the peak leads the audible start by about 1.5 ms, while the 2 ms
    // envelope over a ringing note (bass) crosses its 10 % mark late. A
    // start past the peak let a join's fade reach into the attack (S10
    // bass: the start sat 11 ms after the peak and 9 ms after the note).
    s.start = std::min(std::max(s.start, peak - ms(15.0)), peak);
    s.end = std::clamp(s.t_max, peak + ms(3.0), peak + ms(30.0));
    return s;
}

}  // namespace

FluxParams flux_params(double rate) {
    if (rate <= 50000.0) return {512, 64};
    if (rate <= 100000.0) return {1024, 128};
    return {2048, 256};
}

bool onset_flux(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel, std::vector<float>& f) {
    f.clear();
    const FluxParams fp = flux_params(rate);
    const int N = fp.window, H = fp.hop;
    if (x.size() < std::size_t(N)) return true;
    dsp::RealFft fft;
    if (!fft.prepare(N)) return true;
    const int bins = N / 2;
    const std::size_t n_win = std::size_t(N), n_bins = std::size_t(bins);
    std::vector<double> win(n_win, 0.0), frame(n_win, 0.0), prev(n_bins, 0.0), cur(n_bins, 0.0);
    double wsum = 0.0;
    for (int i = 0; i < N; ++i) wsum += win[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / N);
    std::vector<std::complex<double>> spec(std::size_t(bins) + 1);
    const std::size_t n = (x.size() - std::size_t(N)) / std::size_t(H) + 1;
    f.assign(n, 0.0f);
    for (std::size_t t = 0; t < n; ++t) {
        if ((t & 1023u) == 0 && cancel && cancel->load()) return false;
        const float* p = &x[t * std::size_t(H)];
        double e = 0.0;
        for (int i = 0; i < N; ++i) {
            frame[std::size_t(i)] = p[i] * win[std::size_t(i)];
            e += double(p[i]) * p[i];
        }
        const bool silent = std::sqrt(e / N) < kSilentRms;
        fft.forward(frame.data(), spec.data());
        double s = 0.0;
        for (int k = 0; k < bins; ++k) {
            cur[std::size_t(k)] = silent ? 0.0 : std::log1p(kLogGain * std::abs(spec[std::size_t(k) + 1]) / wsum);
            if (t > 0) s += std::max(0.0, cur[std::size_t(k)] - prev[std::size_t(k)]);
        }
        f[t] = static_cast<float>(s / bins);
        std::swap(prev, cur);
    }
    return true;
}

std::vector<Onset> pick_onsets(const std::vector<float>& f, double rate) {
    std::vector<Onset> out;
    const FluxParams fp = flux_params(rate);
    const double frame_rate = rate / fp.hop;
    std::vector<float> o;
    if (!normalise(f, frame_rate, o)) return out;
    const int n = int(o.size());
    const int half = std::max(2, int(kPeakSeconds * frame_rate));
    // The noise gate: a peak must stand 8 MADs above the function's median,
    // so the steady flicker of a noisy sustained part is never an onset.
    const float gate = median_abs_gate(o);
    for (int t = 1; t + 1 < n; ++t) {
        const float v = o[std::size_t(t)];
        if (v < gate) continue;
        bool top = true;
        for (int d = 1; d <= half && top; ++d) {
            if (t - d >= 0 && o[std::size_t(t - d)] >= v) top = false;
            if (t + d < n && o[std::size_t(t + d)] > v) top = false;
        }
        if (!top) continue;
        // The parabola through the raw flux (4.2), so the local mean does
        // not bend it. The window's centre names the frame.
        const double a = f[std::size_t(t - 1)], b = f[std::size_t(t)], c = f[std::size_t(t + 1)];
        const double den = a - 2.0 * b + c;
        const double shift = den < 0.0 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        Onset on;
        on.peak = (t + shift) * fp.hop + 0.5 * fp.window;
        on.strength = std::min(1.0f, v);
        on.start = on.peak - rate * 0.005;
        on.end = on.peak + rate * 0.005;
        on.sigma = float(rate * 0.003);
        out.push_back(on);
    }
    return out;
}

void shape_onsets(const std::vector<const std::vector<float>*>& members, double rate, std::vector<Onset>& onsets) {
    for (Onset& o : onsets) {
        bool any = false;
        Shape loud;
        double start = 0.0, end = 0.0;
        for (const auto* m : members) {
            const Shape s = member_shape(*m, rate, o.peak);
            if (!s.shows) continue;
            start = any ? std::min(start, s.start) : s.start;
            end = any ? std::max(end, s.end) : s.end;
            if (!any || s.e_max > loud.e_max) loud = s;
            any = true;
        }
        if (!any) continue;  // the soft defaults stand
        o.transient = loud.transient;
        o.start = start;
        o.end = end;
        // A heuristic until M-A calibrates it: 0.5 ms for a 3 ms kick
        // attack, about 3 ms for a 20 ms bass attack.
        o.sigma = float(std::max(rate * 0.0003, (loud.t_max - loud.start) / 6.0));
    }
}

bool detect_onsets(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out) {
    out.clear();
    std::vector<float> sum, f;
    std::vector<const std::vector<float>*> ptrs;
    for (const auto& m : members) {
        if (!onset_flux(m, rate, cancel, f)) return false;
        if (sum.size() < f.size()) sum.resize(f.size(), 0.0f);
        for (std::size_t i = 0; i < f.size(); ++i) sum[i] += f[i];
        ptrs.push_back(&m);
    }
    out = pick_onsets(sum, rate);
    shape_onsets(ptrs, rate, out);
    return true;
}

std::size_t strong_count(const std::vector<Onset>& v) {
    return std::size_t(std::count_if(v.begin(), v.end(), [](const Onset& o) { return o.strength >= kStrongOnset; }));
}

}  // namespace sonora::analyze::synctracks
