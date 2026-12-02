// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/same_source.h"

#include <algorithm>
#include <cmath>

#include "synctracks/foreign.h"
#include "synctracks/matching.h"
#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

// 0.6: two performances cannot put half their notes within 1 ms; unrelated
// heads paired within +-30 ms put about 3 % there, a double about 15 %.
// Measured on the real session: 0.74 to 0.81 same source, 0.02 to 0.04
// unrelated guitars (00.5), so both thresholds sit far inside the gap.
constexpr double kPairMs = 30.0, kCoreMs = 1.0, kConfirmMs = 1.0;
constexpr double kLinked = 0.5, kUnsure = 0.25;

std::vector<double> strong_heads(const std::vector<Onset>& v, double rate) {
    std::vector<double> t;
    for (const Onset& o : own_onsets(v, rate))
        if (o.strength >= kStrongOnset) t.push_back(o.peak);
    return t;
}

std::size_t nearest(const std::vector<double>& v, double x) {
    const auto it = std::lower_bound(v.begin(), v.end(), x);
    std::size_t k = std::size_t(it - v.begin());
    if (k == v.size() || (k > 0 && x - v[k - 1] <= v[k] - x)) k = k > 0 ? k - 1 : 0;
    return k;
}

bool compressed(const std::vector<Onset>& v) {
    return std::any_of(v.begin(), v.end(), [](const Onset& o) { return o.phrase >= 0; });
}

}  // namespace

double source_tightness(const std::vector<Onset>& a, const std::vector<Onset>& b, double rate, double max_lag, double& lag) {
    lag = 0.0;
    const std::vector<double> ta = strong_heads(a, rate), tb = strong_heads(b, rate);
    if (ta.size() < 8 || tb.size() < 8) return 0.0;
    std::vector<Target> ref;
    for (double t : ta) ref.push_back({t, 1.0f});
    std::vector<Onset> ob;
    for (double t : tb) {
        Onset o;
        o.peak = o.start = o.end = t;
        o.strength = 1.0f;
        ob.push_back(o);
    }
    lag = coarse_lag(ob, ref, rate, max_lag).lag;  // b - a
    const double reach = ms_to_frames(rate, kPairMs);
    std::vector<double> d;
    for (std::size_t i = 0; i < tb.size(); ++i) {
        const std::size_t j = nearest(ta, tb[i] - lag);
        if (std::fabs(tb[i] - lag - ta[j]) > reach) continue;
        if (nearest(tb, ta[j] + lag) != i) continue;  // mutually nearest
        d.push_back(tb[i] - ta[j]);
    }
    if (d.empty()) return 0.0;
    const double m = median_of(d), core = ms_to_frames(rate, kCoreMs);
    const std::size_t in = std::size_t(std::count_if(d.begin(), d.end(), [&](double x) { return std::fabs(x - m) <= core; }));
    lag = m;
    return double(in) / double(std::min(ta.size(), tb.size()));
}

std::vector<SourceLink> source_links(const std::vector<const std::vector<Onset>*>& units, double rate, double max_lag) {
    std::vector<SourceLink> out;
    for (std::size_t a = 0; a < units.size(); ++a)
        for (std::size_t b = a + 1; b < units.size(); ++b) {
            if (!compressed(*units[a]) || !compressed(*units[b])) continue;
            SourceLink l;
            double lag = 0.0;
            l.tight = source_tightness(*units[a], *units[b], rate, max_lag, lag);
            if (l.tight < kUnsure) continue;
            const bool a_first = strong_count(*units[a]) >= strong_count(*units[b]);
            l.anchor = a_first ? a : b;
            l.follower = a_first ? b : a;
            l.lag = a_first ? lag : -lag;
            l.linked = l.tight >= kLinked;
            out.push_back(l);
        }
    return out;
}

void confirm_heads(std::vector<Onset>& anchor, const std::vector<Onset>& follower, double lag, double rate) {
    const std::vector<double> t = strong_heads(follower, rate);
    const double reach = ms_to_frames(rate, kConfirmMs);
    for (Onset& o : anchor) {
        if (o.no_cut || t.empty()) continue;
        const std::size_t j = nearest(t, o.peak + lag);
        if (std::fabs(t[j] - o.peak - lag) > reach) o.no_cut = true;
    }
}

}  // namespace sonora::analyze::synctracks
