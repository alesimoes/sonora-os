// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/onsets.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"
#include "synctracks/guitar_unit.h"
#include "synctracks/foreign.h"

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
// 4.2b (M12): onsets are timed on the flux above 1.5 kHz, where an attack
// is over within a hop or two, when that band has its own peak this near.
constexpr double kHighBandHz = 1500.0;
constexpr double kHighNearSeconds = 0.008;
constexpr float kHighMinScale = 0.3f;
constexpr int kHighWindowDivisor = 4;

// The flux less its local mean, rectified, over the mean of its top 5 %.
// `signed_out`, if given, receives the same residual before rectifying,
// on the same scale: the noise gate's statistics.
bool normalise(const std::vector<float>& f, double frame_rate, std::vector<float>& o,
               std::vector<float>* signed_out = nullptr) {
    const std::size_t n = f.size();
    o.assign(n, 0.0f);
    std::vector<float> res(n, 0.0f);
    if (n < 3) return false;
    const std::size_t half = std::max<std::size_t>(2, std::size_t(kMeanSeconds * frame_rate));
    std::vector<double> cum(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) cum[i + 1] = cum[i] + f[i];
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t a = i > half ? i - half : 0, b = std::min(n, i + half + 1);
        res[i] = static_cast<float>(f[i] - (cum[b] - cum[a]) / double(b - a));
        o[i] = std::max(0.0f, res[i]);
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
    if (signed_out) {
        signed_out->resize(n);
        for (std::size_t i = 0; i < n; ++i) (*signed_out)[i] = static_cast<float>(double(res[i]) / double(scale[i]));
    }
    return true;
}

// On the signed residual: the rectified one is zero over half its frames,
// so its median and MAD were 0 and the gate fell to the 0.2 floor, letting
// the beating of a pad or a held chord through as onsets (S19 pad: 242).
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

// The parabola's vertex through f[t-1..t+1], in hops from t (4.2).
double vertex(const std::vector<float>& f, int t) {
    if (t < 1 || std::size_t(t) + 1 >= f.size()) return 0.0;
    const double a = f[std::size_t(t - 1)], b = f[std::size_t(t)], c = f[std::size_t(t + 1)];
    const double den = a - 2.0 * b + c;
    return den < 0.0 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
}

// Where the flux crosses half its rise to the maximum at t, in hops,
// interpolated. The maximum itself comes later the longer the note rings
// (the window keeps filling): in the control table the parabola vertex put
// a click 1.9 ms before a snare with the same start; the rising edge
// depends on the attack only.
double rising_edge(const std::vector<float>& f, int t, int near) {
    if (t < 1 || std::size_t(t) >= f.size()) return double(t);
    const int from = std::max(0, t - near);
    float base = f[std::size_t(t)];
    for (int k = from; k <= t; ++k) base = std::min(base, f[std::size_t(k)]);
    const double level = base + 0.5 * (double(f[std::size_t(t)]) - base);
    for (int k = t; k > from; --k) {
        const double lo = f[std::size_t(k - 1)], hi = f[std::size_t(k)];
        if (lo < level && hi >= level) return double(k - 1) + (level - lo) / (hi - lo);
    }
    return double(t) + vertex(f, t);
}

// 4.2b: the largest local maximum of the normalised high-band flux within
// `near` hops of the full-band peak at t, if it reaches 0.3 of its own
// local scale; else -1.
int high_peak(const std::vector<float>& o, int t, int near) {
    const int n = int(o.size());
    int best = -1;
    for (int k = std::max(1, t - near); k <= std::min(n - 2, t + near); ++k) {
        const float v = o[std::size_t(k)];
        if (v < kHighMinScale || v < o[std::size_t(k - 1)] || v < o[std::size_t(k + 1)]) continue;
        if (best < 0 || v > o[std::size_t(best)]) best = k;
    }
    return best;
}

}  // namespace

FluxParams flux_params(double rate) {
    if (rate <= 50000.0) return {512, 64};
    if (rate <= 100000.0) return {1024, 128};
    return {2048, 256};
}

bool onset_flux(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel, std::vector<float>& f) {
    return onset_flux(x, rate, cancel, f, nullptr);
}

namespace {

// One frame's log magnitudes (4.1) into `cur`, bins 1..n/2.
void log_spectrum(dsp::RealFft& fft, const float* p, const std::vector<double>& win, double wsum, bool silent,
                  std::vector<double>& frame, std::vector<std::complex<double>>& spec, std::vector<double>& cur) {
    const std::size_t n = win.size();
    for (std::size_t i = 0; i < n; ++i) frame[i] = p[i] * win[i];
    fft.forward(frame.data(), spec.data());
    for (std::size_t k = 0; k < cur.size(); ++k)
        cur[k] = silent ? 0.0 : std::log1p(kLogGain * std::abs(spec[k + 1]) / wsum);
}

double rise(const std::vector<double>& cur, const std::vector<double>& prev, std::size_t from) {
    double s = 0.0;
    for (std::size_t k = from; k < cur.size(); ++k) s += std::max(0.0, cur[k] - prev[k]);
    return s;
}

struct Window {
    std::vector<double> w;
    double sum = 0.0;
    explicit Window(int n) : w(std::size_t(n)) {
        for (int i = 0; i < n; ++i) sum += w[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);
    }
};

}  // namespace

bool onset_flux(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel, std::vector<float>& f,
                std::vector<float>* high) {
    f.clear();
    if (high) high->clear();
    const FluxParams fp = flux_params(rate);
    const int N = fp.window, H = fp.hop;
    if (x.size() < std::size_t(N)) return true;
    // 4.2b timing band: a window a quarter as long on the same centres, so a
    // note's ringing fills it within a hop and its decay cannot move the
    // flux maximum (the control table: a 10.7 ms window put a click 1.7 to
    // 1.9 ms before a snare with the same start).
    const int Nh = std::max(16, N / kHighWindowDivisor);
    dsp::RealFft fft, fft_hi;
    if (!fft.prepare(std::uint32_t(N))) return true;
    const bool with_high = high && fft_hi.prepare(std::uint32_t(Nh));
    const Window win(N), win_hi(Nh);
    std::vector<double> frame(static_cast<std::size_t>(N)), frame_hi(static_cast<std::size_t>(Nh));
    std::vector<double> prev(std::size_t(N / 2), 0.0), cur(prev.size(), 0.0);
    std::vector<double> prev_hi(std::size_t(Nh / 2), 0.0), cur_hi(prev_hi.size(), 0.0);
    std::vector<std::complex<double>> spec(std::size_t(N / 2) + 1), spec_hi(std::size_t(Nh / 2) + 1);
    // Bin b of an n-point frame sits at b * rate / n; cur[k] is bin k + 1.
    const std::size_t hi_from = std::size_t(std::max(0, int(std::ceil(kHighBandHz * Nh / rate)) - 1));
    const std::size_t n = (x.size() - std::size_t(N)) / std::size_t(H) + 1;
    f.assign(n, 0.0f);
    if (with_high) high->assign(n, 0.0f);
    for (std::size_t t = 0; t < n; ++t) {
        if ((t & 1023u) == 0 && cancel && cancel->load()) return false;
        const float* p = &x[t * std::size_t(H)];
        double e = 0.0;
        for (int i = 0; i < N; ++i) e += double(p[i]) * p[i];
        const bool silent = std::sqrt(e / N) < kSilentRms;
        log_spectrum(fft, p, win.w, win.sum, silent, frame, spec, cur);
        if (t > 0) f[t] = static_cast<float>(rise(cur, prev, 0) / double(cur.size()));
        std::swap(prev, cur);
        if (!with_high) continue;
        log_spectrum(fft_hi, p + (N - Nh) / 2, win_hi.w, win_hi.sum, silent, frame_hi, spec_hi, cur_hi);
        if (t > 0) (*high)[t] = static_cast<float>(rise(cur_hi, prev_hi, hi_from) / double(cur_hi.size() - hi_from));
        std::swap(prev_hi, cur_hi);
    }
    return true;
}

std::vector<Onset> pick_onsets(const std::vector<float>& f, double rate) { return pick_onsets(f, nullptr, rate); }

std::vector<Onset> pick_onsets(const std::vector<float>& f, const std::vector<float>* high, double rate) {
    std::vector<Onset> out;
    const FluxParams fp = flux_params(rate);
    const double frame_rate = rate / fp.hop;
    std::vector<float> o;
    std::vector<float> residual;
    if (!normalise(f, frame_rate, o, &residual)) return out;
    const int n = int(o.size());
    const int half = std::max(2, int(kPeakSeconds * frame_rate));
    // The noise gate: a peak must stand 8 MADs above the function's median,
    // so the steady flicker of a noisy sustained part is never an onset.
    const float gate = median_abs_gate(residual);
    std::vector<float> o_hi;
    const bool use_high = high && high->size() == f.size() && normalise(*high, frame_rate, o_hi);
    const int near = std::max(1, int(std::lround(kHighNearSeconds * frame_rate)));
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
        const int th = use_high ? high_peak(o_hi, t, near) : -1;
        Onset on;
        on.high_band = th >= 0;
        on.peak = (on.high_band ? rising_edge(*high, th, near) : rising_edge(f, t, near)) * fp.hop + 0.5 * fp.window;
        on.strength = std::min(1.0f, v);
        on.start = on.peak - rate * 0.005;
        on.end = on.peak + rate * 0.005;
        on.sigma = float(rate * (on.high_band ? 0.003 : 0.006));
        out.push_back(on);
    }
    return out;
}

bool OnsetPlacer::prepare(const std::vector<float>& flux, const std::vector<float>& high, double rate) {
    const FluxParams fp = flux_params(rate);
    const double frame_rate = rate / fp.hop;
    f_ = &flux;
    high_ = &high;
    rate_ = rate;
    hop_ = fp.hop;
    half_window_ = 0.5 * fp.window;
    near_ = std::max(1, int(std::lround(kHighNearSeconds * frame_rate)));
    if (!normalise(flux, frame_rate, o_)) return false;
    use_high_ = high.size() == flux.size() && normalise(high, frame_rate, o_hi_);
    return true;
}

int OnsetPlacer::frame_of(double peak) const {
    // The rising edge lies before the residual's maximum, within the 30 ms
    // the picker calls one event.
    const int n = int(o_.size());
    const int from = std::max(0, int(std::floor((peak - half_window_) / hop_)) - 2);
    const int to = std::min(n - 1, from + 4 + int(std::lround(kPeakSeconds * rate_ / hop_)));
    int best = std::clamp(from, 0, std::max(0, n - 1));
    for (int k = from; k <= to; ++k)
        if (o_[std::size_t(k)] > o_[std::size_t(best)]) best = k;
    return best;
}

void OnsetPlacer::place(int t, Onset& on) const {
    const int th = use_high_ ? high_peak(o_hi_, t, near_) : -1;
    on.high_band = th >= 0;
    on.peak = (on.high_band ? rising_edge(*high_, th, near_) : rising_edge(*f_, t, near_)) * hop_ + half_window_;
    on.start = on.peak - rate_ * 0.005;
    on.end = on.peak + rate_ * 0.005;
    on.sigma = float(rate_ * (on.high_band ? 0.003 : 0.006));
}

double OnsetPlacer::place_full(int t) const { return rising_edge(*f_, t, near_) * hop_ + half_window_; }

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
        if (!o.high_band) o.sigma *= 2.0f;  // 4.2b: timed on the full band
    }
}

namespace {

// 4.2b at a quarter of the hop: the timing band's flux on frames 16
// samples apart (48 kHz) around one onset, summed over the members. At the
// detection hop the interpolated position carried a bias that depended on
// where the attack fell between two frames (S1: 0.9 ms at +55 ms, exact at
// whole hops); only these few frames per onset are computed.
struct FineBand {
    int window = 128, hop = 16;
    std::size_t from = 0;  // first bin index of the band in a log spectrum
    dsp::RealFft fft;
    std::vector<double> win, frame, cur, prev;
    std::vector<std::complex<double>> spec;
    double wsum = 0.0;
    std::vector<float> buf;

    bool prepare(double rate) {
        const FluxParams fp = flux_params(rate);
        window = std::max(16, fp.window / kHighWindowDivisor);
        hop = std::max(1, fp.hop / 4);
        if (!fft.prepare(std::uint32_t(window))) return false;
        const Window w(window);
        win = w.w;
        wsum = w.sum;
        frame.assign(std::size_t(window), 0.0);
        cur.assign(std::size_t(window / 2), 0.0);
        prev = cur;
        spec.assign(std::size_t(window / 2) + 1, std::complex<double>());
        buf.assign(std::size_t(window), 0.0f);
        from = std::size_t(std::max(0, int(std::ceil(kHighBandHz * window / rate)) - 1));
        return from < cur.size();
    }

    // Linear magnitudes of the frame centred on `centre` into `cur` (4.2b,
    // revised for S21): the log lifts a -25 dB bleed 20 ms away to nearly
    // the main attack's height and pulled the vertex 1.8 ms toward it.
    void spectrum(const std::vector<float>& x, std::int64_t centre) {
        const std::int64_t a = centre - window / 2;
        double e = 0.0;
        for (int i = 0; i < window; ++i) {
            const std::int64_t k = a + i;
            buf[std::size_t(i)] = k >= 0 && k < std::int64_t(x.size()) ? x[std::size_t(k)] : 0.0f;
            e += double(buf[std::size_t(i)]) * buf[std::size_t(i)];
        }
        const bool silent = std::sqrt(e / window) < kSilentRms;
        for (std::size_t i = 0; i < win.size(); ++i) frame[i] = buf[i] * win[i];
        fft.forward(frame.data(), spec.data());
        for (std::size_t k = 0; k < cur.size(); ++k) cur[k] = silent ? 0.0 : std::abs(spec[k + 1]) / wsum;
    }
};

// The timing band's linear flux on the frames around `o`, from bin `from`
// up, summed over the members; returns the index of its maximum near the
// coarse position (-1: none) and fills `flux` and `first`.
int fine_flux(const std::vector<const std::vector<float>*>& members, double rate, FineBand& fb, const Onset& o,
              std::size_t from, std::vector<float>& flux, std::int64_t& first) {
    const int reach = std::max(2, int(std::lround(kHighNearSeconds * rate / fb.hop)));
    first = std::int64_t(std::llround(o.peak)) - std::int64_t(reach) * fb.hop;
    flux.assign(std::size_t(2 * reach + 1), 0.0f);
    for (const auto* m : members) {
        fb.spectrum(*m, first - fb.hop);
        std::swap(fb.prev, fb.cur);
        for (std::size_t j = 0; j < flux.size(); ++j) {
            fb.spectrum(*m, first + std::int64_t(j) * fb.hop);
            flux[j] += static_cast<float>(rise(fb.cur, fb.prev, from) / double(fb.cur.size() - from));
            std::swap(fb.prev, fb.cur);
        }
    }
    // The coarse position is within a detection hop of the attack: look for
    // the maximum within half the reach of it, the rise before it.
    int best = -1;
    for (int j = reach / 2; j <= reach + reach / 2; ++j)
        if (best < 0 || flux[std::size_t(j)] > flux[std::size_t(best)]) best = j;
    return best >= 0 && flux[std::size_t(best)] > 0.0f ? best : -1;
}

void refine_onset(const std::vector<const std::vector<float>*>& members, double rate, FineBand& fb, Onset& o) {
    std::vector<float> flux;
    std::int64_t first = 0;
    const int best = fine_flux(members, rate, fb, o, fb.from, flux, first);
    if (best >= 0) o.peak = double(first) + rising_edge(flux, best, best) * fb.hop;
}

// The foreign-onset rule (foreign.cpp, design 4.2c) replaced the +-40 ms
// satellite rule, which missed bleed far from any note.
void refine_onsets(const std::vector<const std::vector<float>*>& members, double rate, std::vector<Onset>& onsets) {
    FineBand fb;
    if (!fb.prepare(rate)) return;
    for (Onset& o : onsets)
        if (o.high_band) refine_onset(members, rate, fb, o);
}

}  // namespace

namespace {

// Sets the detection function to 0 within +-half of each frame in `mask`
// (4.2c's second pick) and flags those frames. Flux frame t is centred on
// t * hop + window / 2.
std::vector<bool> mask_flux(const std::vector<double>& mask, double half, double rate, std::vector<float>& f,
                            std::vector<float>& hi) {
    const FluxParams fp = flux_params(rate);
    std::vector<bool> masked(f.size(), false);
    for (double p : mask) {
        const double c = p - 0.5 * fp.window;
        const std::int64_t a = std::max<std::int64_t>(0, std::int64_t(std::ceil((c - half) / fp.hop)));
        const std::int64_t b = std::min<std::int64_t>(std::int64_t(f.size()) - 1, std::int64_t(std::floor((c + half) / fp.hop)));
        for (std::int64_t t = a; t <= b; ++t) f[std::size_t(t)] = 0.0f, hi[std::size_t(t)] = 0.0f, masked[std::size_t(t)] = true;
    }
    return masked;
}

// A peak the mask made is not an onset (deviation, ADR-0353 amendments):
// cut at +-6 ms, the foreign attack's own slope stands as a peak at the
// mask's edge, one per masked onset at one fixed delay, which passed the
// second pick's test as "the unit's notes" in every zero-scatter control.
// A real hidden note (S21b) has a rise of its own: a local maximum of the
// unmasked function, outside the mask, within 3 frames of the pick.
bool own_rise(const std::vector<float>& f, const std::vector<bool>& masked, const Onset& o, double rate) {
    const FluxParams fp = flux_params(rate);
    const std::int64_t t0 = std::llround((o.peak - 0.5 * fp.window) / fp.hop);
    for (std::int64_t t = std::max<std::int64_t>(1, t0 - 3); t <= t0 + 3 && t + 1 < std::int64_t(f.size()); ++t) {
        const std::size_t k = std::size_t(t);
        if (!masked[k] && f[k] > 0.0f && f[k] >= f[k - 1] && f[k] >= f[k + 1]) return true;
    }
    return false;
}

}  // namespace

namespace {

bool sum_flux(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
              std::vector<float>& sum, std::vector<float>& sum_hi, std::vector<const std::vector<float>*>& ptrs) {
    std::vector<float> f, f_hi;
    for (const auto& m : members) {
        if (!onset_flux(m, rate, cancel, f, &f_hi)) return false;
        if (sum.size() < f.size()) sum.resize(f.size(), 0.0f), sum_hi.resize(f.size(), 0.0f);
        for (std::size_t i = 0; i < f.size(); ++i) sum[i] += f[i], sum_hi[i] += f_hi[i];
        ptrs.push_back(&m);
    }
    return true;
}

// The detector: 4.2c's second pick when `mask` is not empty, and the guitar
// repairs (sync-tracks-guitar.md 0.3, 00.3) on a compressed unit only;
// every other unit is detected exactly as before (G12 asserts it against
// detect_onsets_clean).
bool detect_core(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                 std::vector<Onset>& out, const GuitarRepairs& which, const std::vector<double>& mask, double mask_half) {
    out.clear();
    std::vector<float> sum, sum_hi;
    std::vector<const std::vector<float>*> ptrs;
    if (!sum_flux(members, rate, cancel, sum, sum_hi, ptrs)) return false;
    const LevelCurve level = level_curve(ptrs, rate);
    const bool compressed = which.force != 0 ? which.force > 0 : compression(level, ptrs, rate).compressed;
    if (!mask.empty()) {
        const std::vector<float> unmasked = sum;
        const std::vector<bool> masked = mask_flux(mask, mask_half, rate, sum, sum_hi);
        out = pick_onsets(sum, &sum_hi, rate);
        out.erase(std::remove_if(out.begin(), out.end(), [&](const Onset& o) { return !own_rise(unmasked, masked, o, rate); }),
                  out.end());
    } else {
        out = pick_onsets(sum, &sum_hi, rate);
    }
    GuitarState gs;
    gs.which = which;
    if (compressed) guitar_before_refine(sum, sum_hi, rate, level, out, gs);
    refine_onsets(ptrs, rate, out);
    // The timing band reads the unmasked audio: a pick placed within the
    // mask, or within the band's own reach (8 ms) beyond it, is timed on
    // the foreign onset's tail (deviation, ADR-0353 amendments: S21b had
    // two bass notes placed 13.5 and 15.9 ms after a hit instead of 20,
    // each wanting a piece of its own). Dropped, it rides with its piece.
    if (!mask.empty()) {
        const double reach = mask_half + kHighNearSeconds * rate;
        const auto near_mask = [&](const Onset& o) {
            const auto it = std::lower_bound(mask.begin(), mask.end(), o.peak - reach);
            return it != mask.end() && *it <= o.peak + reach;
        };
        // Repair 3's per-onset state follows the onsets it belongs to.
        if (compressed && gs.last.size() == out.size()) {
            std::size_t w = 0;
            for (std::size_t i = 0; i < out.size(); ++i)
                if (!near_mask(out[i])) gs.last[w] = gs.last[i], gs.spread[w] = gs.spread[i], ++w;
            gs.last.resize(w), gs.spread.resize(w);
        }
        out.erase(std::remove_if(out.begin(), out.end(), near_mask), out.end());
    }
    shape_onsets(ptrs, rate, out);
    measure_amplitude(ptrs, rate, out);
    // No tempo yet: +-4 s (4.2c); the pipeline marks again over two bars.
    mark_foreign(out, 4.0 * rate);
    if (compressed && !guitar_after_shape(ptrs, rate, cancel, gs, out)) return false;
    return true;
}

}  // namespace

bool detect_onsets(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out) {
    return detect_core(members, rate, cancel, out, GuitarRepairs{}, {}, 0.0);
}

bool detect_onsets(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out, const GuitarRepairs& which) {
    return detect_core(members, rate, cancel, out, which, {}, 0.0);
}

bool detect_onsets(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out, const std::vector<double>& mask, double mask_half) {
    return detect_core(members, rate, cancel, out, GuitarRepairs{}, mask, mask_half);
}

bool detect_onsets_clean(const std::vector<std::vector<float>>& members, double rate, std::vector<Onset>& out) {
    out.clear();
    std::vector<float> sum, sum_hi;
    std::vector<const std::vector<float>*> ptrs;
    sum_flux(members, rate, nullptr, sum, sum_hi, ptrs);
    out = pick_onsets(sum, &sum_hi, rate);
    refine_onsets(ptrs, rate, out);
    shape_onsets(ptrs, rate, out);
    measure_amplitude(ptrs, rate, out);
    // No tempo yet: +-4 s (4.2c); the pipeline marks again over two bars.
    mark_foreign(out, 4.0 * rate);
    return true;
}

std::size_t strong_count(const std::vector<Onset>& v) {
    return std::size_t(std::count_if(v.begin(), v.end(), [](const Onset& o) { return o.strength >= kStrongOnset; }));
}

}  // namespace sonora::analyze::synctracks
