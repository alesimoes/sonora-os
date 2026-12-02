// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/drum_windows.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

namespace sonora::analyze::synctracks::phase2 {

namespace {

constexpr double kPi = 3.14159265358979323846;

double huber(double r, double c) {
    const double a = std::fabs(r);
    return a <= c ? r * r : 2.0 * c * a - c * c;
}

double huber_weight(double r, double c) {
    const double a = std::fabs(r);
    return a <= c ? 1.0 : c / a;
}

double mean_weight_of(const std::vector<BeatEvidence>& beats) {
    double s = 0.0;
    int n = 0;
    for (const auto& b : beats)
        if (b.weight > 0.0) s += b.weight, ++n;
    return n ? s / n : 1.0;
}

// The beat's weight in the cost, normalised so the price gamma (in squared
// frames) compares with a residual sum of unit-weight beats.
double norm_weight(const BeatEvidence& b, double mean_weight) {
    return std::max(0.25, std::min(4.0, b.weight / mean_weight));
}

// The window [k0, k1) in beats of bars [a, b); the last bar takes the trailing beats.
int beat_end(int b, int bars_full, int bpb, int nb) { return b >= bars_full ? nb : b * bpb; }

std::vector<double> solve_tridiagonal(std::vector<double> d, std::vector<double> e, std::vector<double> r) {
    const std::size_t n = d.size();
    for (std::size_t i = 1; i < n; ++i) {
        const double m = e[i - 1] / d[i - 1];
        d[i] -= m * e[i - 1];
        r[i] -= m * r[i - 1];
    }
    std::vector<double> x(n);
    x[n - 1] = r[n - 1] / d[n - 1];
    for (std::size_t i = n - 1; i-- > 0;) x[i] = (r[i] - e[i] * x[i + 1]) / d[i];
    return x;
}

}  // namespace

double window_cost(const std::vector<BeatEvidence>& beats, int k0, int k1, double c, double mean_weight) {
    std::vector<double> ks, ys, ws;
    for (int k = std::max(0, k0); k < k1 && k < int(beats.size()); ++k) {
        if (beats[std::size_t(k)].weight <= 0.0) continue;
        ks.push_back(double(k));
        ys.push_back(beats[std::size_t(k)].y);
        ws.push_back(norm_weight(beats[std::size_t(k)], mean_weight));
    }
    if (ks.size() < 3) return 0.0;
    std::vector<double> h(ks.size(), 1.0);
    double a = 0.0, slope = 0.0;
    for (int iter = 0; iter < 4; ++iter) {
        double sw = 0, sk = 0, sy = 0;
        for (std::size_t i = 0; i < ks.size(); ++i) sw += ws[i] * h[i], sk += ws[i] * h[i] * ks[i], sy += ws[i] * h[i] * ys[i];
        const double mk = sk / sw, my = sy / sw;
        double skk = 0, sky = 0;
        for (std::size_t i = 0; i < ks.size(); ++i) {
            const double w = ws[i] * h[i], dk = ks[i] - mk;
            skk += w * dk * dk, sky += w * dk * (ys[i] - my);
        }
        slope = skk > 0.0 ? sky / skk : 0.0;
        a = my - slope * mk;
        for (std::size_t i = 0; i < ks.size(); ++i) h[i] = huber_weight(ys[i] - a - slope * ks[i], c);
    }
    double cost = 0.0;
    for (std::size_t i = 0; i < ks.size(); ++i) cost += ws[i] * huber(ys[i] - a - slope * ks[i], c);
    return cost;
}

WindowCut cut_windows(const std::vector<BeatEvidence>& beats, int bpb, double s) {
    WindowCut cut;
    const int nb = int(beats.size());
    bpb = std::max(1, bpb);
    const int bars = nb / bpb;
    if (nb < 2) return cut;
    if (bars < 2) {
        cut.knots = {0, nb - 1};
        cut.is_break = {false};
        return cut;
    }
    std::vector<bool> silent(std::size_t(bars), true);
    int m = 0;
    for (int k = 0; k < nb; ++k)
        if (beats[std::size_t(k)].weight > 0.0) silent[std::size_t(std::min(bars - 1, k / bpb))] = false, ++m;
    // Segments: a run of >= 2 silent bars is a break (forced, its own window).
    struct Seg { int a, b; bool brk; };
    std::vector<Seg> segs;
    for (int j = 0; j < bars;) {
        int e = j;
        while (e < bars && silent[std::size_t(e)] == silent[std::size_t(j)]) ++e;
        const bool brk = silent[std::size_t(j)] && e - j >= 2;
        if (!segs.empty() && segs.back().brk == brk) segs.back().b = e;
        else segs.push_back({j, e, brk});
        j = e;
    }
    // A playing stretch under two bars cannot be a window: it joins the break beside it.
    for (std::size_t i = 0; i < segs.size(); ++i)
        if (!segs[i].brk && segs[i].b - segs[i].a < 2 && segs.size() > 1) segs[i].brk = true;
    std::vector<Seg> merged;
    for (const Seg& g : segs) {
        if (!merged.empty() && merged.back().brk == g.brk) merged.back().b = g.b;
        else merged.push_back(g);
    }
    const double mw = mean_weight_of(beats), c = 2.5 * s;
    const double gamma = 4.0 * s * s * std::log(double(std::max(2, m)));
    const double inf = std::numeric_limits<double>::infinity();
    for (const Seg& g : merged) {
        if (g.brk) {
            cut.knots.push_back(g.a * bpb);
            cut.is_break.push_back(true);
            continue;
        }
        const int n = g.b - g.a;
        std::vector<double> best(std::size_t(n) + 1, inf);
        std::vector<int> from(std::size_t(n) + 1, -1);
        best[0] = 0.0;
        for (int b = 2; b <= n; ++b)
            for (int a = 0; a + 2 <= b; ++a) {
                if (best[std::size_t(a)] == inf) continue;
                const int k0 = (g.a + a) * bpb, k1 = beat_end(g.a + b, bars, bpb, nb);
                const double v = best[std::size_t(a)] + window_cost(beats, k0, k1, c, mw) + (a > 0 ? gamma : 0.0);
                if (v < best[std::size_t(b)]) best[std::size_t(b)] = v, from[std::size_t(b)] = a;
            }
        std::vector<int> starts;
        for (int b = n; b > 0; b = from[std::size_t(b)]) starts.push_back(from[std::size_t(b)]);
        std::reverse(starts.begin(), starts.end());
        for (int a : starts) {
            cut.knots.push_back((g.a + a) * bpb);
            cut.is_break.push_back(false);
        }
    }
    cut.knots.push_back(nb - 1);
    return cut;
}

DrumGrid fit_grid(const std::vector<BeatEvidence>& beats, const WindowCut& cut, double s) {
    DrumGrid g;
    const std::size_t nk = cut.knots.size();
    if (nk < 2) return g;
    g.knot_k = cut.knots;
    g.beats = int(beats.size());
    const double mw = mean_weight_of(beats), c = 2.5 * s;
    std::vector<double> x(nk);
    for (std::size_t j = 0; j < nk; ++j) x[j] = beats[std::size_t(cut.knots[j])].rough;
    std::vector<double> h(beats.size(), 1.0);
    for (int iter = 0; iter < 5; ++iter) {
        std::vector<double> d(nk, 0.0), e(nk - 1, 0.0), r(nk, 0.0);
        std::size_t j = 0;
        for (std::size_t k = 0; k < beats.size(); ++k) {
            while (j + 2 < nk && int(k) >= cut.knots[j + 1]) ++j;
            if (beats[k].weight <= 0.0) continue;
            const double span = double(cut.knots[j + 1] - cut.knots[j]);
            const double lam = span > 0.0 ? (double(k) - cut.knots[j]) / span : 0.0;
            const double w = norm_weight(beats[k], mw) * h[k], a = 1.0 - lam, b = lam;
            d[j] += w * a * a, d[j + 1] += w * b * b, e[j] += w * a * b;
            r[j] += w * a * beats[k].y, r[j + 1] += w * b * beats[k].y;
        }
        // A faint pull of each knot to the rough pulse keeps a knot with no
        // hits beside it (a break at an end) determined.
        for (std::size_t q = 0; q < nk; ++q) {
            const double eps = 1e-6;
            d[q] += eps;
            r[q] += eps * beats[std::size_t(cut.knots[q])].rough;
        }
        x = solve_tridiagonal(d, e, r);
        g.knot_t = x;
        for (std::size_t k = 0; k < beats.size(); ++k)
            if (beats[k].weight > 0.0) h[k] = huber_weight(beats[k].y - g.at(double(k)), c);
    }
    g.knot_t = x;
    return g;
}

// The window's concentration (design 18.3, R_j) is taken on the beat
// evidence y_k the grid was fitted to, one value per beat, on the circle of
// g's sixteenth. It used to be taken on every backbone hit at 4 and 3
// cycles per beat: a live kit's 32nd-note double kick (a stroke every P/8,
// 70 ms at 107 bpm) puts every other stroke at phase pi on the sixteenth
// circle, so the runs cancelled and a steady drummer read 0.07 to 0.56
// (owner's live session, 2026-12-02; ADR-0353 amendment "Window confidence
// on the beat evidence"). y_k is the weighted median of the backbone near
// the beat, so what the kit plays between beats (32nds, triplets, flams)
// no longer enters, and the sixteenth scale is kept: scatter s gives
// R = exp(-(2 pi s / (P/4))^2 / 2), 0.63 for 21.5 ms at 107 bpm, while
// evidence spread evenly over track_beats' +-50 ms reach gives
// sinc(2 pi 50 / 140) = 0.35, under the 0.5 gate.
std::vector<TempoWindow> describe_windows(const DrumGrid& grid, const WindowCut& cut, const std::vector<BeatEvidence>& beats,
                                          const std::vector<DrumHit>& hits, double rate, int bpb) {
    std::vector<TempoWindow> out;
    if (grid.empty()) return out;
    bpb = std::max(1, bpb);
    const std::size_t nw = cut.knots.size() - 1;
    std::vector<int> count(nw, 0), evidence(nw, 0);
    std::vector<std::complex<double>> z(nw);
    const double front = grid.knot_k.front(), back = grid.knot_k.back();
    for (const DrumHit& h : hits) {
        if (h.ghost || h.secondary) continue;
        const double u = grid.position(h.t);
        if (u < front - 0.5 || u > back + 0.5) continue;
        const int j = grid.window_of(std::max(front, std::min(back, u)));
        if (j >= 0) ++count[std::size_t(j)];
    }
    for (const BeatEvidence& b : beats) {
        if (b.weight <= 0.0 || b.k < front || b.k > back) continue;
        const int j = grid.window_of(double(b.k));
        if (j < 0) continue;
        ++evidence[std::size_t(j)];
        z[std::size_t(j)] += std::polar(1.0, 2.0 * kPi * 4.0 * (grid.position(b.y) - double(b.k)));
    }
    for (std::size_t j = 0; j < nw; ++j) {
        TempoWindow w;
        w.k_first = cut.knots[j];
        w.k_last = cut.knots[j + 1];
        w.bar_first = w.k_first / bpb + 1;
        w.bar_last = j + 1 < nw ? w.k_last / bpb : (w.k_last) / bpb + 1;
        if (w.bar_last < w.bar_first) w.bar_last = w.bar_first;
        w.from_frame = grid.knot_t[j];
        w.to_frame = grid.knot_t[j + 1];
        const int span = w.k_last - w.k_first;
        w.period = span > 0 ? (w.to_frame - w.from_frame) / span : 0.0;
        w.bpm = w.period > 0.0 ? 60.0 * rate / w.period : 0.0;
        w.phase_s = w.from_frame / rate;
        w.hits = count[j];
        const int n = evidence[j];
        const double r = n ? std::abs(z[j]) / n : 0.0;
        // Two bars of 4/4 with evidence on every beat earn full weight: the
        // shortest window the programme cuts (the first rule's 16 hits were
        // two bars of a two-hit-per-beat backbone).
        w.confidence = std::min(1.0, n / 8.0) * r;
        w.is_break = cut.is_break[j];
        w.usable = !w.is_break && w.confidence >= 0.5;
        out.push_back(w);
    }
    return out;
}

}  // namespace sonora::analyze::synctracks::phase2
