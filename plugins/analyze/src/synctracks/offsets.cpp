// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/offsets.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::synctracks {

namespace {

// A stretch needs this many matches to stand on its own; fewer take the
// neighbour's offset and add no cut.
constexpr std::size_t kMinMatches = 3;

std::size_t nearest(const std::vector<Onset>& v, double at, float min_strength) {
    auto it = std::lower_bound(v.begin(), v.end(), at, [](const Onset& o, double f) { return o.frame < f; });
    std::size_t best = v.size();
    double bd = 0.0;
    auto consider = [&](std::size_t i) {
        if (i >= v.size() || v[i].strength < min_strength) return;
        const double d = std::fabs(v[i].frame - at);
        if (best == v.size() || d < bd) best = i, bd = d;
    };
    const std::size_t k = std::size_t(it - v.begin());
    // Weak neighbours are skipped, so look a few either side.
    for (std::size_t j = 0; j < 4; ++j) {
        if (k >= j + 1) consider(k - j - 1);
        consider(k + j);
    }
    return best;
}

struct Work {
    std::vector<double> values;
    double first_at = 0.0, last_at = 0.0;
    double start = 0.0;
};

double mad_of(const std::vector<double>& v, double m) {
    std::vector<double> d;
    d.reserve(v.size());
    for (double x : v) d.push_back(std::fabs(x - m));
    return median_of(std::move(d));
}

Stretch finish(const Work& w, const OffsetSettings& s) {
    Stretch st;
    st.start = w.start;
    st.first_at = w.first_at;
    st.last_at = w.last_at;
    st.count = w.values.size();
    const double m = median_of(w.values);
    st.offset = std::int64_t(std::llround(-m));
    st.mad = mad_of(w.values, m);
    const double spread = std::max(1.0, s.max_lag / 4.0);
    const double consistency = std::clamp(1.0 - st.mad / spread, 0.0, 1.0);
    st.confidence = consistency * std::min(1.0, double(st.count) / double(kMinMatches + 1));
    return st;
}

void absorb(Work& into, const Work& from) {
    into.values.insert(into.values.end(), from.values.begin(), from.values.end());
    into.first_at = std::min(into.first_at, from.first_at);
    into.last_at = std::max(into.last_at, from.last_at);
}

// Merges neighbours that would not change anything, and weak or short
// stretches into the neighbour nearest in offset, until none is left.
void merge(std::vector<Work>& w, const OffsetSettings& s) {
    for (bool changed = true; changed && w.size() > 1;) {
        changed = false;
        for (std::size_t i = 0; i + 1 < w.size(); ++i) {
            const double a = median_of(w[i].values), b = median_of(w[i + 1].values);
            if (std::fabs(a - b) <= s.change) {
                absorb(w[i], w[i + 1]);
                w.erase(w.begin() + std::ptrdiff_t(i + 1));
                changed = true;
                break;
            }
        }
        if (changed) continue;
        for (std::size_t i = 0; i < w.size(); ++i) {
            const double end = i + 1 < w.size() ? w[i + 1].start : w[i].last_at;
            const bool weak = w[i].values.size() < kMinMatches;
            const double begin = i == 0 ? w[i].first_at : w[i].start;
            const bool short_ = i + 1 < w.size() && end - begin < s.min_frames;
            if (!weak && !short_) continue;
            const double m = median_of(w[i].values);
            std::size_t to = i == 0 ? 1 : i - 1;
            if (i > 0 && i + 1 < w.size() &&
                std::fabs(median_of(w[i + 1].values) - m) < std::fabs(median_of(w[i - 1].values) - m))
                to = i + 1;
            const double start = std::min(w[i].start, w[to].start);
            absorb(w[to], w[i]);
            w[to].start = start;
            w.erase(w.begin() + std::ptrdiff_t(i));
            changed = true;
            break;
        }
    }
    if (!w.empty()) w.front().start = 0.0;
}

}  // namespace

double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    const std::size_t h = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(h), v.end());
    if (v.size() % 2) return v[h];
    const double hi = v[h];
    return 0.5 * (hi + *std::max_element(v.begin(), v.begin() + std::ptrdiff_t(h)));
}

std::vector<Delta> match_onsets(const std::vector<Onset>& unit, const std::vector<Onset>& reference,
                                const OffsetSettings& s) {
    std::vector<Delta> out;
    for (std::size_t i = 0; i < unit.size(); ++i) {
        if (unit[i].strength < s.min_strength) continue;
        const std::size_t r = nearest(reference, unit[i].frame, s.min_strength);
        if (r == reference.size()) continue;
        const double d = unit[i].frame - reference[r].frame;
        if (std::fabs(d) > s.max_lag) continue;
        if (nearest(unit, reference[r].frame, s.min_strength) != i) continue;
        out.push_back({unit[i].frame, d});
    }
    return out;
}

std::vector<Stretch> segment_deltas(const std::vector<Delta>& deltas, std::size_t, const OffsetSettings& s) {
    std::vector<Work> w;
    if (deltas.empty()) return {};
    w.push_back({{deltas[0].delta}, deltas[0].at, deltas[0].at, 0.0});
    for (std::size_t i = 1; i < deltas.size(); ++i) {
        Work& cur = w.back();
        const double m = median_of(cur.values);
        const double tol = std::max(s.change, 3.0 * mad_of(cur.values, m));
        const double d = deltas[i].delta;
        if (std::fabs(d - m) <= tol) {
            cur.values.push_back(d);
            cur.last_at = deltas[i].at;
            continue;
        }
        const bool confirmed = i + 1 < deltas.size() && std::fabs(deltas[i + 1].delta - d) <= tol &&
                               std::fabs(deltas[i + 1].delta - m) > tol;
        if (!confirmed) continue;  // an outlier: a flam, a ghost note, a mismatch
        w.push_back({{d}, deltas[i].at, deltas[i].at, deltas[i].at});
    }
    merge(w, s);
    std::vector<Stretch> out;
    for (const Work& x : w) out.push_back(finish(x, s));
    return out;
}

double unit_confidence(const std::vector<Stretch>& stretches, std::size_t strong_onsets) {
    if (stretches.empty() || strong_onsets == 0) return 0.0;
    double matched = 0.0, weighted = 0.0;
    for (const Stretch& s : stretches) {
        matched += double(s.count);
        weighted += s.confidence * double(s.count);
    }
    const double share = std::min(1.0, matched / double(strong_onsets));
    return matched > 0.0 ? share * (weighted / matched) : 0.0;
}

}  // namespace sonora::analyze::synctracks
