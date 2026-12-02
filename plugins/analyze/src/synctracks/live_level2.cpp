// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/live_level2.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "synctracks/sync_math.h"
#include "synctracks/tempo.h"

namespace sonora::analyze::synctracks {

namespace {

bool by_time(const Target& a, const Target& b) { return a.at < b.at; }

auto first_from(const std::vector<Target>& v, double from) {
    return std::lower_bound(v.begin(), v.end(), from, [](const Target& t, double x) { return t.at < x; });
}

auto first_onset_from(const std::vector<Onset>& on, double from) {
    return std::lower_bound(on.begin(), on.end(), from, [](const Onset& o, double x) { return o.peak < x; });
}

bool near_a_head(const std::vector<Target>& heads, double t, double w) {
    auto it = first_from(heads, t - w);
    return it != heads.end() && it->at <= t + w;
}

// One window's lag: the peak of the onset - head histogram (2 ms bins,
// [1 2 1] smoothed) and the share of heads within one bin of it.
bool window_lag(const std::vector<double>& own, const std::vector<Target>& heads, double from, double to, double reach,
                double rate, double& lag) {
    const double bin = ms_to_frames(rate, 2.0);
    const int half = int(std::ceil(reach / bin));
    std::vector<double> h(std::size_t(2 * half + 1), 0.0);
    std::size_t n_heads = 0, n_own = 0;
    for (auto it = first_from(heads, from); it != heads.end() && it->at < to; ++it) {
        ++n_heads;
        auto o = std::lower_bound(own.begin(), own.end(), it->at - reach);
        for (; o != own.end() && *o <= it->at + reach; ++o) h[std::size_t(int(std::lround((*o - it->at) / bin)) + half)] += 1.0;
    }
    for (auto o = std::lower_bound(own.begin(), own.end(), from); o != own.end() && *o < to; ++o) ++n_own;
    if (n_heads < kLagMinHeads || n_own == 0) return false;
    std::vector<double> sm(h.size(), 0.0);
    for (std::size_t i = 0; i < h.size(); ++i)
        sm[i] = 2.0 * h[i] + (i > 0 ? h[i - 1] : 0.0) + (i + 1 < h.size() ? h[i + 1] : 0.0);
    const std::size_t pk = std::size_t(std::max_element(sm.begin(), sm.end()) - sm.begin());
    double held = h[pk] + (pk > 0 ? h[pk - 1] : 0.0) + (pk + 1 < h.size() ? h[pk + 1] : 0.0);
    held = std::min(held, double(std::min(n_heads, n_own)));
    if (held < double(kLagMinHeads) || held / double(std::min(n_heads, n_own)) < kLagConfident) return false;
    lag = (double(pk) - double(half)) * bin;
    return true;
}

// The local lag's window centre for target t, with no confident window: the fallback.
double centre(const LagCurve& c, double t, double fallback) { return c.lag_at(t, fallback); }

}  // namespace

std::vector<Target> subdivision_targets(const std::vector<Target>& kit_hits, const std::vector<Target>& heads,
                                        const std::vector<double>& beats, double scan, double rate) {
    std::vector<Target> out;
    const std::vector<double> sb = smoothed_beats(beats);
    std::vector<bool> used(kit_hits.size(), false);
    for (std::size_t k = 0; k + 1 < sb.size(); ++k) {
        const double sixteenth = 0.25 * (sb[k + 1] - sb[k]);
        if (!(sixteenth > 0.0)) continue;
        const double w = std::min(scan > 0.0 ? scan : sixteenth, 0.45 * sixteenth);
        for (int q = 1; q <= 3; ++q) {
            const double g = sb[k] + double(q) * sixteenth;
            std::size_t best = kit_hits.size();
            for (auto it = first_from(kit_hits, g - w); it != kit_hits.end() && it->at <= g + w; ++it) {
                const std::size_t i = std::size_t(it - kit_hits.begin());
                if (used[i] || near_a_head(heads, it->at, w)) continue;
                if (best == kit_hits.size() || it->strength > kit_hits[best].strength) best = i;
            }
            if (best == kit_hits.size()) continue;
            used[best] = true;
            Target t;
            t.at = kit_hits[best].at;
            t.strength = 0.5f;
            t.sub = true;
            out.push_back(t);
        }
    }
    std::sort(out.begin(), out.end(), by_time);
    return out;
}

std::vector<Target> merge_targets(const std::vector<Target>& heads, const std::vector<Target>& subs) {
    std::vector<Target> out = heads;
    out.insert(out.end(), subs.begin(), subs.end());
    std::stable_sort(out.begin(), out.end(), by_time);
    return out;
}

double LagCurve::lag_at(double t, double fallback) const {
    if (at.empty()) return fallback;
    if (t <= at.front()) return lag.front();
    if (t >= at.back()) return lag.back();
    const std::size_t i = std::size_t(std::upper_bound(at.begin(), at.end(), t) - at.begin());
    const double u = (t - at[i - 1]) / (at[i] - at[i - 1]);
    return lag[i - 1] + u * (lag[i] - lag[i - 1]);
}

LagCurve local_lag_curve(const std::vector<Onset>& own, const std::vector<Target>& heads, const std::vector<double>& beats,
                         int beats_per_bar, double reach, double rate) {
    LagCurve c;
    const std::vector<double> sb = smoothed_beats(beats);
    const std::size_t bpb = std::size_t(std::max(1, beats_per_bar));
    const std::size_t span = std::size_t(kLagWindowBars) * bpb, hop = std::size_t(kLagHopBars) * bpb;
    if (sb.size() <= span || !(reach > 0.0)) return c;
    std::vector<double> peaks;
    for (const Onset& o : own)
        if (o.strength >= kStrongOnset) peaks.push_back(o.peak);
    std::sort(peaks.begin(), peaks.end());
    for (std::size_t k = 0; k + span < sb.size() + hop; k += hop) {
        const std::size_t end = std::min(k + span, sb.size() - 1);
        if (end <= k) break;
        ++c.windows;
        double lag = 0.0;
        if (!window_lag(peaks, heads, sb[k], sb[end], reach, rate, lag)) continue;
        c.at.push_back(0.5 * (sb[k] + sb[end]));
        c.lag.push_back(lag);
    }
    return c;
}

double level2_matches(const std::vector<Onset>& on, const std::vector<Target>& targets, double scan, double beat,
                      const LagCurve& curve, double lag, std::vector<Match>& m, Level2Counts& c) {
    m.clear();
    c = Level2Counts{};
    std::vector<bool> taken(on.size(), false);
    // Heads first, then subdivisions: a beat head owns the note it takes.
    for (int pass = 0; pass < 2; ++pass) {
        const bool subs = pass == 1;
        for (std::size_t ti = 0; ti < targets.size(); ++ti) {
            if (targets[ti].sub != subs) continue;
            const double at = targets[ti].at + centre(curve, targets[ti].at, lag);
            double spacing = 2.0 * beat;
            if (ti > 0) spacing = std::min(spacing, targets[ti].at - targets[ti - 1].at);
            if (ti + 1 < targets.size()) spacing = std::min(spacing, targets[ti + 1].at - targets[ti].at);
            const double w = std::min(scan, 0.45 * spacing);
            const double look = subs ? 0.5 * spacing : 2.0 * beat;
            double nearest = std::numeric_limits<double>::infinity();
            std::size_t best = on.size();
            for (auto it = first_onset_from(on, at - look); it != on.end() && it->peak <= at + look; ++it) {
                const double dd = std::fabs(it->peak - at);
                nearest = std::min(nearest, dd);
                const std::size_t i = std::size_t(it - on.begin());
                if (dd <= w && !taken[i] && (best == on.size() || it->strength > on[best].strength)) best = i;
            }
            if (!subs) {
                if (!std::isfinite(nearest)) {
                    ++c.silent;
                    continue;
                }
                if (nearest > beat) continue;
                ++c.active;
            } else {
                if (!std::isfinite(nearest)) continue;
                ++c.sub_active;
            }
            if (best == on.size()) {
                c.beyond += !subs;
                continue;
            }
            // Counted as covered before the edge and ambiguity cuts, as the
            // beat-only rule did: the unit plays there, in reach.
            if (subs) ++c.sub_matched;
            else ++c.matched;
            const double d = std::fabs(on[best].peak - at);
            if (d > 0.9 * w) {
                c.edge += !subs;
                continue;
            }
            if (spacing < 2.0 * beat && std::fabs(d - 0.5 * spacing) <= kAmbiguousShare * spacing) {
                ++c.ambiguous;
                continue;
            }
            taken[best] = true;
            Match x;
            x.onset = best;
            x.at = on[best].peak;
            x.target = targets[ti].at;
            x.delta = x.at - x.target;
            x.conf = on[best].strength;
            x.sigma = std::max(1.0, double(on[best].sigma));
            x.weight = x.conf / (x.sigma * x.sigma);
            x.head = !subs;
            x.window = w;
            m.push_back(x);
        }
    }
    std::sort(m.begin(), m.end(), [](const Match& a, const Match& b) { return a.at < b.at; });
    return c.active ? double(c.matched) / double(c.active) : 0.0;
}

}  // namespace sonora::analyze::synctracks
