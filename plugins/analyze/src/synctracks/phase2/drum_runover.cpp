// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/drum_runover.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::synctracks::phase2 {

namespace {

double rms(const std::vector<float>& x, double from, double to) {
    const std::int64_t n = std::int64_t(x.size());
    const std::int64_t a = std::max<std::int64_t>(0, std::int64_t(from)), b = std::min<std::int64_t>(n, std::int64_t(to));
    if (b <= a) return 0.0;
    double e = 0.0;
    for (std::int64_t i = a; i < b; ++i) e += double(x[std::size_t(i)]) * x[std::size_t(i)];
    return std::sqrt(e / double(b - a));
}

// The nearest sixteenth of the grid (18.5: the nearest beat, the nearest
// sixteenth for a hit between beats).
double grid_slot(const DrumGrid& g, double t) { return std::round(g.position(t) * 4.0) / 4.0; }

void place(RunOver& r, double slot, int bpb) {
    const double bar0 = std::floor(slot / bpb);
    r.bar = int(bar0) + 1;
    r.beat = slot - bar0 * bpb + 1.0;
}

}  // namespace

bool lands_on_body(const std::vector<float>& x, double t, double rate) {
    const double w = 0.020 * rate;
    const double after = rms(x, t, t + w);
    return after > 0.0 && rms(x, t - w, t) > 0.35 * after;
}

std::vector<RunOver> find_runovers(const std::vector<DrumHit>& hits, const DrumGrid& grid, double rate, int bpb,
                                   const AudioOf& audio) {
    std::vector<RunOver> out;
    if (grid.empty()) return out;
    bpb = std::max(1, bpb);
    std::vector<const DrumHit*> kicks, snares;
    for (const DrumHit& h : hits) {
        if (h.ghost || h.secondary) continue;
        if (h.role == DrumRole::kick) kicks.push_back(&h);
        else if (h.role == DrumRole::snare) snares.push_back(&h);
    }
    const double ms = rate / 1000.0, no_room = 6.0 * ms;
    for (std::size_t i = 0; i + 1 < kicks.size(); ++i) {
        const DrumHit& a = *kicks[i];
        const DrumHit& b = *kicks[i + 1];
        const double sa = grid_slot(grid, a.t), sb = grid_slot(grid, b.t);
        const double G = grid.at(sb) - grid.at(sa), I = b.t - a.t;
        if (G <= 0.0 || !(I < G - std::max(15.0 * ms, 0.12 * G))) continue;
        RunOver r;
        r.kind = RunOverKind::rushed;
        r.t1 = a.t;
        r.t2 = b.t;
        r.interval_ms = I / ms;
        r.grid_ms = G / ms;
        const std::vector<float>* x = audio ? audio(b.track) : nullptr;
        r.on_body = x && lands_on_body(*x, b.t, rate);
        r.too_close = b.start - a.end < no_room;
        r.severity = r.too_close ? RunOverSeverity::too_close : r.on_body ? RunOverSeverity::on_body : RunOverSeverity::normal;
        place(r, sb, bpb);
        out.push_back(r);
    }
    for (const DrumHit* k : kicks) {
        const auto it = std::lower_bound(snares.begin(), snares.end(), k->t, [](const DrumHit* h, double x) { return h->t < x; });
        const DrumHit* best = nullptr;
        if (it != snares.end()) best = *it;
        if (it != snares.begin() && (!best || k->t - (*(it - 1))->t < best->t - k->t)) best = *(it - 1);
        if (!best) continue;
        const double dt = std::fabs(best->t - k->t);
        const double sk = grid_slot(grid, k->t), ss = grid_slot(grid, best->t);
        const bool split_unison = sk == ss && dt > 15.0 * ms;
        const bool crowded = sk != ss && dt < 30.0 * ms;
        if (!split_unison && !crowded) continue;
        RunOver r;
        r.kind = RunOverKind::on_snare;
        const DrumHit& first = k->t <= best->t ? *k : *best;
        const DrumHit& second = k->t <= best->t ? *best : *k;
        r.t1 = first.t;
        r.t2 = second.t;
        r.interval_ms = dt / ms;
        r.grid_ms = std::fabs(grid.at(ss) - grid.at(sk)) / ms;
        const std::vector<float>* x = audio ? audio(k->track) : nullptr;
        r.on_body = x && k == &second && lands_on_body(*x, k->t, rate);
        r.too_close = second.start - first.end < no_room && first.role == second.role;
        r.severity = r.too_close ? RunOverSeverity::too_close : r.on_body ? RunOverSeverity::on_body : RunOverSeverity::normal;
        place(r, sk, bpb);
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const RunOver& a, const RunOver& b) { return a.t2 < b.t2; });
    return out;
}

}  // namespace sonora::analyze::synctracks::phase2
