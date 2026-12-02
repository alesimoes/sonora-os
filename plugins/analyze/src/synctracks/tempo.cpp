// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/tempo.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <complex>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;

bool near_ratio(double a, double b, double pct) {
    return a > 0.0 && b > 0.0 && std::fabs(std::log2(a / b)) < std::log2(1.0 + pct);
}

// The fused octave's factor for one source: T_s = f * target, f in {1, 2, 1/2}.
double octave_factor(double ts, double target) {
    for (double f : {1.0, 2.0, 0.5})
        if (near_ratio(ts, f * target, 0.02)) return f;
    return 0.0;
}

// Beats of a source carried to the fused octave: every other one when the
// source counted twice as fast, the midpoints added when half as fast.
std::vector<double> at_octave(const std::vector<double>& b, double f) {
    std::vector<double> out;
    if (f == 1.0) return b;
    if (f == 2.0) {
        for (std::size_t i = 0; i < b.size(); i += 2) out.push_back(b[i]);
        return out;
    }
    for (std::size_t i = 0; i < b.size(); ++i) {
        out.push_back(b[i]);
        if (i + 1 < b.size()) out.push_back(0.5 * (b[i] + b[i + 1]));
    }
    return out;
}

double drift_of(const std::vector<double>& e) {
    std::vector<double> a(e.size());
    for (std::size_t i = 0; i < e.size(); ++i) a[i] = std::fabs(e[i]);
    std::sort(a.begin(), a.end());
    const std::size_t drop = std::size_t(std::floor(0.02 * double(a.size())));
    return a.empty() ? 0.0 : a[a.size() - 1 - std::min(drop, a.size() - 1)];
}

// 5.3 (54fa0e7e2): what tells a click from a free pulse is whether the
// error accumulates. s1 is the beat-to-beat scatter; wander the largest
// 8-beat running median of e after dropping the largest 2 %.
double s1_of(const std::vector<double>& e) {
    if (e.size() < 3) return 0.0;
    std::vector<double> d;
    for (std::size_t k = 1; k < e.size(); ++k) d.push_back(e[k] - e[k - 1]);
    const double med = median_of(d);
    for (double& x : d) x = std::fabs(x - med);
    return 1.4826 * median_of(d) / std::sqrt(2.0);
}

double wander_of(const std::vector<double>& e) {
    if (e.empty()) return 0.0;
    std::vector<double> m;
    for (std::size_t k = 0; k < e.size(); ++k) {
        const std::size_t w = std::min<std::size_t>(8, e.size());
        const std::size_t a = std::min(k >= 4 ? k - 4 : 0, e.size() - w);
        m.push_back(median_of({e.begin() + std::ptrdiff_t(a), e.begin() + std::ptrdiff_t(a + w)}));
    }
    return drift_of(m);
}

struct Line {
    double t0 = 0.0, period = 0.0, sd = 0.0, drift = 0.0, s1 = 0.0, wander = 0.0;
    std::vector<double> n;
};

std::vector<double> residuals(const std::vector<double>& b, const std::vector<double>& n, double t0, double p) {
    std::vector<double> e(b.size());
    for (std::size_t k = 0; k < b.size(); ++k) e[k] = b[k] - (t0 + p * n[k]);
    return e;
}

double intercept(const std::vector<double>& b, const std::vector<double>& n, double p) {
    std::vector<double> r(b.size());
    for (std::size_t k = 0; k < b.size(); ++k) r[k] = b[k] - p * n[k];
    return median_of(r);
}

// Theil-Sen over pairs at least 8 beats apart, at most 20,000 of them by a
// fixed stride, so the result does not depend on a random draw (5.3).
double theil_sen(const std::vector<double>& b, const std::vector<double>& n, double p0) {
    const std::size_t m = b.size();
    std::size_t total = 0;
    for (std::size_t i = 0; i < m; ++i)
        for (std::size_t j = i + 1; j < m; ++j)
            if (n[j] - n[i] >= 8.0) ++total;
    if (total == 0) return p0;
    const std::size_t stride = (total + 19999) / 20000;
    std::vector<double> slopes;
    std::size_t c = 0;
    for (std::size_t i = 0; i < m; ++i)
        for (std::size_t j = i + 1; j < m; ++j)
            if (n[j] - n[i] >= 8.0 && (c++ % stride) == 0) slopes.push_back((b[j] - b[i]) / (n[j] - n[i]));
    return median_of(slopes);
}

Line fit_line(const std::vector<double>& b, double p0) {
    Line l;
    l.n.assign(b.size(), 0.0);
    for (std::size_t k = 1; k < b.size(); ++k)
        l.n[k] = l.n[k - 1] + std::max(1.0, std::round((b[k] - b[k - 1]) / p0));
    l.period = theil_sen(b, l.n, p0);
    l.t0 = intercept(b, l.n, l.period);
    const auto e = residuals(b, l.n, l.t0, l.period);
    const double med = median_of(e);
    std::vector<double> dev(e.size());
    for (std::size_t k = 0; k < e.size(); ++k) dev[k] = std::fabs(e[k] - med);
    l.sd = 1.4826 * median_of(dev);
    l.drift = drift_of(e);
    l.s1 = s1_of(e);
    l.wander = wander_of(e);
    return l;
}

bool locally_steady(const std::vector<double>& b, const std::vector<double>& n) {
    std::vector<double> iv;
    for (std::size_t k = 0; k + 1 < b.size(); ++k) iv.push_back((b[k + 1] - b[k]) / std::max(1.0, n[k + 1] - n[k]));
    if (iv.size() < 8) return true;
    std::vector<double> local;
    for (std::size_t k = 0; k + 8 <= iv.size(); ++k) local.push_back(median_of({iv.begin() + std::ptrdiff_t(k), iv.begin() + std::ptrdiff_t(k + 8)}));
    const double m = median_of(local);
    for (double v : local)
        if (std::fabs(v / m - 1.0) > 0.02) return false;
    return true;
}

double fused_winner(const std::vector<TempoSource>& src, const std::vector<double>& w) {
    static const double kF[] = {1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0};
    static const double kG[] = {0.25, 0.5, 0.25, 1.0, 0.25, 0.5, 0.25};
    std::vector<double> score(src.size(), 0.0);
    for (std::size_t c = 0; c < src.size(); ++c)
        for (std::size_t s = 0; s < src.size(); ++s) {
            double best = 0.0;
            for (int k = 0; k < 7; ++k)
                if (near_ratio(kF[k] * src[s].bpm, src[c].bpm, 0.02)) best = std::max(best, kG[k]);
            score[c] += w[s] * best;
        }
    std::size_t win = 0;
    for (std::size_t c = 1; c < src.size(); ++c)
        if (score[c] > score[win]) win = c;
    // A prior only breaks ties (tempo_track.h holds the same).
    const auto in_prior = [&](std::size_t c) { return src[c].bpm >= 70.0 && src[c].bpm <= 140.0; };
    if (!in_prior(win))
        for (std::size_t c = 0; c < src.size(); ++c)
            if (in_prior(c) && score[c] >= 0.95 * score[win]) {
                win = c;
                break;
            }
    return src[win].bpm;
}

}  // namespace

const char* tempo_class_name(TempoClass c) {
    switch (c) {
    case TempoClass::click: return "click";
    case TempoClass::steady: return "steady";
    case TempoClass::variable: return "variable";
    }
    return "variable";
}

TempoEstimate fuse_tempo(const std::vector<TempoSource>& sources, double rate, const SessionTempo& session) {
    TempoEstimate t;
    std::vector<TempoSource> src;
    for (const auto& s : sources)
        if (s.bpm > 0.0 && s.beats.size() >= 4) src.push_back(s);
    if (src.empty()) return t;
    std::vector<double> w(src.size());
    double wsum = 0.0;
    for (std::size_t s = 0; s < src.size(); ++s) wsum += w[s] = std::max(1e-6, src[s].confidence) * std::log(1.0 + double(src[s].strong));
    double target = fused_winner(src, w);
    // The operator's number settles what a tracker cannot (5.2).
    bool settled = false;
    if (session.set)
        for (double f : {0.5, 1.0, 2.0})
            if (near_ratio(f * session.bpm, target, 0.02)) {
                target /= f;
                settled = true;
                break;
            }
    // S6: the kit said 120 while the mix and a jittered bassline said 60;
    // the named reference is the operator's choice, as the session's number.
    if (!settled && session.reference_bpm > 0.0)
        for (double f : {0.5, 2.0})
            if (near_ratio(f * session.reference_bpm, target, 0.02)) {
                target /= f;
                break;
            }
    double agree = 0.0;
    std::size_t best = src.size();
    double best_f = 0.0;
    for (std::size_t s = 0; s < src.size(); ++s) {
        const double f = octave_factor(src[s].bpm, target);
        if (f == 1.0) agree += w[s];
        else if (src[s].bpm > 0.0 && f != 0.0) t.candidates.push_back(src[s].bpm);
        if (f == 0.0) continue;
        // A source at the fused octave first, then the heaviest.
        const bool better = best == src.size() || (f == 1.0 && best_f != 1.0) || ((f == 1.0) == (best_f == 1.0) && w[s] > w[best]);
        if (better) best = s, best_f = f;
    }
    if (best == src.size()) return t;
    t.agree = wsum > 0.0 ? agree / wsum : 0.0;
    t.strength = src[best].confidence;
    t.beats = at_octave(src[best].beats, best_f);
    if (t.beats.size() < 4) return t;
    const double p0 = 60.0 * rate / target;
    Line l = fit_line(t.beats, p0);
    if (!(l.period > 0.0)) return t;
    const double m = double(t.beats.size());
    // 5.3: sd_e floored at the detector's resolution, so a noiseless signal
    // cannot claim zero uncertainty and snap to any round value near it.
    const double sigma_p = std::max(l.sd, ms_to_frames(rate, 0.25)) * std::sqrt(12.0 / (m * (m * m - 1.0)));
    t.found = true;
    t.period = l.period;
    t.t0 = l.t0;
    t.sd = l.sd;
    t.drift = l.drift;
    t.bpm = 60.0 * rate / l.period;
    t.sigma_bpm = t.bpm * sigma_p / l.period;
    const double ms20 = ms_to_frames(rate, 20.0), ms10 = ms_to_frames(rate, 10.0);
    t.s1 = l.s1;
    t.wander = l.wander;
    if (l.wander <= std::max(ms10, 1.5 * l.s1) && l.s1 <= ms20) t.klass = TempoClass::click;
    else t.klass = locally_steady(t.beats, l.n) ? TempoClass::steady : TempoClass::variable;
    if (t.klass != TempoClass::click) return t;
    // 5.3 rounding: B (the session tempo, else the nearest 0.5) replaces the
    // measurement only inside its own uncertainty and when fixing the period
    // to B adds at most 2 ms of drift: 97.3 is not 97.5, a true 120 is 120.
    const bool at_session = session.set && session.bpm > 0.0;
    const double snap = at_session ? session.bpm : std::round(t.bpm * 2.0) / 2.0;
    if (std::fabs(t.bpm - snap) > 3.0 * t.sigma_bpm) return t;
    const double ps = 60.0 * rate / snap;
    const double t0s = intercept(t.beats, l.n, ps);
    if (wander_of(residuals(t.beats, l.n, t0s, ps)) <= l.wander + ms_to_frames(rate, 2.0)) {
        t.snapped = true;
        t.bpm = snap;
        t.period = ps;
        t.t0 = t0s;
        if (at_session) {
            const double ph = std::fmod(t0s, ps);
            const double off = std::min(std::fabs(ph), ps - std::fabs(ph));
            t.session_grid = off <= ms_to_frames(rate, 15.0);
        }
    }
    return t;
}

BeatGrid beat_grid(const TempoEstimate& t, const SessionTempo& s, double rate, double frames) {
    BeatGrid g;
    if (!t.found) return g;
    g.period = t.period;
    if (t.session_grid) {
        const double p = 60.0 * rate / s.bpm;
        for (std::int64_t k = 0; double(k) * p < frames; ++k) {
            g.beats.push_back(double(k) * p);
            g.downbeat.push_back(k % std::max(1, s.beats_per_bar) == 0);
        }
        return g;
    }
    g.beats = t.beats;
    g.downbeat.assign(g.beats.size(), false);
    return g;
}

namespace {

// Each beat replaced by a least-squares line through it and its four
// neighbours each side. Tracked beats follow the onsets they were tracked
// from, so a part with 25 ms of jitter measured tight (0.93) against its
// own beats and was chosen as reference (S29, measured 2026-12-01); the
// line keeps a drift or a tempo step (over a few beats) and drops the
// per-beat scatter.
std::vector<double> smooth_beats(const std::vector<double>& beats) {
    const std::size_t n = beats.size();
    if (n < 9) return beats;
    std::vector<double> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t lo = i >= 4 ? std::min(i - 4, n - 9) : 0, hi = lo + 9;
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        for (std::size_t k = lo; k < hi; ++k) {
            const double x = double(k) - double(i);
            sx += x, sy += beats[k], sxx += x * x, sxy += x * beats[k];
        }
        const double m = 9.0, b = (m * sxy - sx * sy) / (m * sxx - sx * sx);
        out[i] = (sy - b * sx) / m;
    }
    return out;
}

}  // namespace

std::vector<double> smoothed_beats(const std::vector<double>& tracked) { return smooth_beats(tracked); }

double tightness(const std::vector<Onset>& onsets, const std::vector<double>& tracked, int* sub_out) {
    if (tracked.size() < 2) return 0.0;
    const std::vector<double> beats = smooth_beats(tracked);
    double best = 0.0;
    for (int sub : {4, 3}) {
        std::complex<double> acc(0.0, 0.0);
        double sum = 0.0;
        for (const Onset& o : onsets) {
            if (o.strength < kStrongOnset) continue;
            auto it = std::upper_bound(beats.begin(), beats.end(), o.peak);
            if (it == beats.begin() || it == beats.end()) continue;
            const double a = *(it - 1), b = *it;
            const double x = double(sub) * (o.peak - a) / (b - a);
            const double phi = 2.0 * kPi * (x - std::floor(x));
            acc += double(o.strength) * std::polar(1.0, phi);
            sum += o.strength;
        }
        if (sum > 0.0 && std::abs(acc) / sum > best) {
            best = std::abs(acc) / sum;
            if (sub_out) *sub_out = sub;
        }
    }
    return best;
}

double spread_ms(double r, const std::vector<double>& beats, int sub, double rate) {
    if (beats.size() < 2 || sub <= 0) return std::numeric_limits<double>::infinity();
    std::vector<double> d;
    for (std::size_t i = 1; i < beats.size(); ++i) d.push_back(beats[i] - beats[i - 1]);
    std::nth_element(d.begin(), d.begin() + std::ptrdiff_t(d.size() / 2), d.end());
    const double p_sub = d[d.size() / 2] / double(sub);
    if (!(r > 0.0)) return std::numeric_limits<double>::infinity();
    return 1000.0 * (p_sub / (2.0 * kPi)) * std::sqrt(std::max(0.0, -2.0 * std::log(std::min(1.0, r)))) / rate;
}

std::size_t near_beat(const std::vector<double>& beats, double t, double tol) {
    auto it = std::lower_bound(beats.begin(), beats.end(), t);
    std::size_t best = beats.size();
    double bd = tol;
    for (auto k : {it - beats.begin() - 1, it - beats.begin()}) {
        if (k < 0 || std::size_t(k) >= beats.size()) continue;
        const double d = std::fabs(beats[std::size_t(k)] - t);
        if (d <= bd) bd = d, best = std::size_t(k);
    }
    return best;
}

double coverage(const std::vector<Onset>& onsets, const std::vector<double>& beats, double rate) {
    if (beats.empty()) return 0.0;
    std::vector<double> strong;
    for (const Onset& o : onsets)
        if (o.strength >= kStrongOnset) strong.push_back(o.peak);
    std::size_t hit = 0;
    for (double b : beats) hit += near_beat(strong, b, ms_to_frames(rate, 30.0)) < strong.size();
    return double(hit) / double(beats.size());
}

}  // namespace sonora::analyze::synctracks
