// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/drum_windows.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

namespace sonora::analyze::synctracks::phase2 {

namespace {

constexpr double kPi = 3.14159265358979323846;
// ADR-0353 "Window price", revision 1: the cheaper price applies only inside
// a run of monotone slope changes (a global factor 0.25 split a steady
// drummer in 3 songs of 4), and not to the run's end windows, which keep
// this much of their bars as one window (re-cutting them split flat playing).
constexpr double kRampPriceFactor = 0.25;
constexpr double kPlateauKeep = 0.75;
constexpr std::size_t kRampMinWindows = 3;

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

// The Huber line through the beats [k0, k1) that have evidence.
struct WindowLine {
    double slope = 0.0, cost = 0.0;
};

WindowLine window_line(const std::vector<BeatEvidence>& beats, int k0, int k1, double c, double mean_weight) {
    std::vector<double> ks, ys, ws;
    for (int k = std::max(0, k0); k < k1 && k < int(beats.size()); ++k) {
        if (beats[std::size_t(k)].weight <= 0.0) continue;
        ks.push_back(double(k));
        ys.push_back(beats[std::size_t(k)].y);
        ws.push_back(norm_weight(beats[std::size_t(k)], mean_weight));
    }
    if (ks.size() < 3) return {};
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
    return {slope, cost};
}

}  // namespace

double window_cost(const std::vector<BeatEvidence>& beats, int k0, int k1, double c, double mean_weight) {
    return window_line(beats, k0, k1, c, mean_weight).cost;
}

namespace {

// A stretch of bars [a, b): playing, or a break kept whole.
struct Seg {
    int a, b;
    bool brk;
};

std::vector<Seg> merge_alike(const std::vector<Seg>& segs) {
    std::vector<Seg> out;
    for (const Seg& g : segs) {
        if (!out.empty() && out.back().brk == g.brk) out.back().b = g.b;
        else out.push_back(g);
    }
    return out;
}

// A run of >= 2 silent bars is a break (forced, its own window).
std::vector<Seg> playing_segments(const std::vector<bool>& silent) {
    const int bars = int(silent.size());
    std::vector<Seg> segs;
    for (int j = 0; j < bars;) {
        int e = j;
        while (e < bars && silent[std::size_t(e)] == silent[std::size_t(j)]) ++e;
        segs.push_back({j, e, silent[std::size_t(j)] && e - j >= 2});
        j = e;
    }
    segs = merge_alike(segs);
    // A playing stretch under two bars cannot be a window: it joins the break beside it.
    for (std::size_t i = 0; i < segs.size(); ++i)
        if (!segs[i].brk && segs[i].b - segs[i].a < 2 && segs.size() > 1) segs[i].brk = true;
    return merge_alike(segs);
}

// What both passes of the programme share.
struct CutContext {
    const std::vector<BeatEvidence>& beats;
    int bpb, bars;
    double mean_weight, scatter;

    double huber_c() const { return 2.5 * scatter; }
    int first_beat(int bar) const { return bar * bpb; }
    int end_beat(int bar) const { return beat_end(bar, bars, bpb, int(beats.size())); }
    WindowLine line(int bar0, int bar1) const {
        return window_line(beats, first_beat(bar0), end_beat(bar1), huber_c(), mean_weight);
    }
};

// The exact programme over the bar lines of [first, last]: for every bar
// line b, the cheapest windows of >= 2 bars covering [first, b) at `gamma`
// per extra window.
struct Programme {
    int first;
    std::vector<double> best;
    std::vector<int> from;

    // Their starting bars.
    std::vector<int> starts(int b) const {
        std::vector<int> out;
        for (int q = b - first; q > 0; q = from[std::size_t(q)]) out.push_back(first + from[std::size_t(q)]);
        std::reverse(out.begin(), out.end());
        return out;
    }
};

Programme solve(const CutContext& cx, int first, int last, double gamma) {
    const int n = last - first;
    const double inf = std::numeric_limits<double>::infinity();
    Programme p{first, std::vector<double>(std::size_t(n) + 1, inf), std::vector<int>(std::size_t(n) + 1, -1)};
    p.best[0] = 0.0;
    for (int b = 2; b <= n; ++b)
        for (int a = 0; a + 2 <= b; ++a) {
            if (p.best[std::size_t(a)] == inf) continue;
            const double v = p.best[std::size_t(a)] + cx.line(first + a, first + b).cost + (a > 0 ? gamma : 0.0);
            if (v < p.best[std::size_t(b)]) p.best[std::size_t(b)] = v, p.from[std::size_t(b)] = a;
        }
    return p;
}

// The sign of the tempo change at each inner bound of a cut, from each
// window's own line: +1, -1 or 0.
std::vector<int> slope_changes(const CutContext& cx, const std::vector<int>& starts, int last) {
    std::vector<double> slope;
    for (std::size_t i = 0; i < starts.size(); ++i)
        slope.push_back(cx.line(starts[i], i + 1 < starts.size() ? starts[i + 1] : last).slope);
    std::vector<int> d;
    for (std::size_t i = 0; i + 1 < slope.size(); ++i) d.push_back((slope[i + 1] > slope[i]) - (slope[i + 1] < slope[i]));
    return d;
}

// describe_windows' verdict (confidence >= 0.5) on a cut of one playing
// stretch; neither the hits nor the rate enter it.
std::vector<bool> usable_windows(const CutContext& cx, const std::vector<int>& starts, int last) {
    WindowCut cut;
    for (int a : starts) cut.knots.push_back(cx.first_beat(a));
    cut.knots.push_back(std::min(cx.end_beat(last), int(cx.beats.size()) - 1));
    cut.is_break.assign(starts.size(), false);
    const DrumGrid grid = fit_grid(cx.beats, cut, cx.scatter);
    std::vector<bool> usable;
    for (const TempoWindow& w : describe_windows(grid, cut, cx.beats, {}, 1.0, cx.bpb)) usable.push_back(w.usable);
    return usable;
}

// Windows [i, j] of a cut.
struct Run {
    std::size_t i, j;
};

// The maximal runs of >= kRampMinWindows usable windows whose slope changes
// share one non-zero sign. Where a rise turns into a fall, two runs share
// the turning window.
std::vector<Run> ramps(const std::vector<int>& d, const std::vector<bool>& usable) {
    std::vector<Run> out;
    for (std::size_t i = 0; i < d.size();) {
        std::size_t j = i;
        while (j < d.size() && d[j] != 0 && d[j] == d[i] && usable[j] && usable[j + 1]) ++j;
        if (j - i + 1 >= kRampMinWindows) out.push_back({i, j});
        i = std::max(j, i + 1);
    }
    return out;
}

// The bars an end window of `n` bars may give to its run: a quarter at most,
// never going under 2. A turning window gives a quarter to each side, so its
// middle half stays.
int plateau_give(int n, bool shared) {
    if (shared) return n / 4;
    return n - std::max(2, int(std::ceil(kPlateauKeep * n)));
}

// Bar lines from lo to hi inclusive.
struct Reach {
    int lo, hi;
};

// One run between its outer bounds [a, e): the head plateau ends at a bar h
// of `head`, the tail plateau starts at a bar t of `tail`, and [h, t) is cut
// freely at `gamma`; the three are chosen together. Returns h, the inner
// starts and t.
std::vector<int> cut_ramp(const CutContext& cx, int a, int e, Reach head, Reach tail, double gamma) {
    std::vector<int> out;
    double best = std::numeric_limits<double>::infinity();
    for (int h = head.lo; h <= head.hi; ++h) {
        const Programme p = solve(cx, h, tail.hi, gamma);
        const double before = cx.line(a, h).cost;
        for (int t = std::max(tail.lo, h + 2); t <= tail.hi; ++t) {
            const double v = before + p.best[std::size_t(t - h)] + cx.line(t, e).cost;
            if (v >= best) continue;
            best = v;
            out = p.starts(t);
            out.push_back(t);
        }
    }
    return out;
}

// Pass 2: each run is cut again between its own outer bounds; the windows
// outside the runs stay as pass 1 left them.
std::vector<int> refine_ramps(const CutContext& cx, const std::vector<int>& starts, int last, double gamma) {
    if (starts.size() < kRampMinWindows) return starts;
    const std::vector<Run> runs = ramps(slope_changes(cx, starts, last), usable_windows(cx, starts, last));
    std::vector<int> bound = starts;  // pass 1's bar lines
    bound.push_back(last);
    std::vector<int> out;
    std::size_t next = 0;  // pass 1's first start not yet taken over
    for (std::size_t r = 0; r < runs.size(); ++r) {
        const std::size_t i = runs[r].i, j = runs[r].j;
        while (next <= i) out.push_back(bound[next++]);
        const bool shares_head = r > 0 && runs[r - 1].j == i;
        const bool shares_tail = r + 1 < runs.size() && runs[r + 1].i == j;
        const int head = plateau_give(bound[i + 1] - bound[i], shares_head);
        const int tail = plateau_give(bound[j + 1] - bound[j], shares_tail);
        // out.back() is the head window's start: where the run before left
        // its tail knot, when the two share it.
        const std::vector<int> mid = cut_ramp(cx, out.back(), bound[j + 1], {bound[i + 1] - head, bound[i + 1]},
                                              {bound[j], bound[j] + tail}, gamma);
        out.insert(out.end(), mid.begin(), mid.end());
        next = j + 1;
    }
    while (next < starts.size()) out.push_back(bound[next++]);
    return out;
}

}  // namespace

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
    const CutContext cx{beats, bpb, bars, mean_weight_of(beats), s};
    const double gamma = 4.0 * s * s * std::log(double(std::max(2, m)));
    for (const Seg& g : playing_segments(silent)) {
        if (g.brk) {
            cut.knots.push_back(g.a * bpb);
            cut.is_break.push_back(true);
            continue;
        }
        for (int a : refine_ramps(cx, solve(cx, g.a, g.b, gamma).starts(g.b), g.b, kRampPriceFactor * gamma)) {
            cut.knots.push_back(a * bpb);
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
        // A cut of one playing stretch (pass 2) is fitted on its own beats:
        // extrapolated to, another stretch's tempo drags the end windows.
        for (std::size_t k = std::size_t(cut.knots.front()); k <= std::size_t(cut.knots.back()); ++k) {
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
