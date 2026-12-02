// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/live_tempo.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "synctracks/foreign.h"
#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kFps = 100.0;            // pulse-train frames per second
constexpr double kSmoothSigma = 2.0;      // frames: 20 ms, about a loose drummer's scatter
constexpr int kSmoothRadius = 5;
constexpr double kMinBpm = 60.0, kMaxBpm = 200.0, kBpmStep = 0.1;
constexpr double kPreferredBpm = 120.0, kPreferenceOctaves = 0.5;
// Ellis's alpha, against a unit's impulses totalling kUnitWeight: 100 let
// the beats wander off the kit in the fills (measured, on-beat scatter 50 ms
// against 32 at 400).
constexpr double kTransitionWeight = 400.0;
constexpr double kUnitWeight = 1000.0;
constexpr double kOnBeatMs = 60.0;
constexpr double kMergeMs = 15.0;

std::vector<double> strong_own(const std::vector<Onset>& on, double rate, std::vector<float>* strength = nullptr) {
    std::vector<double> t;
    for (const Onset& o : own_onsets(on, rate))
        if (o.strength >= kStrongOnset) {
            t.push_back(o.peak);
            if (strength) strength->push_back(o.strength);
        }
    return t;
}

// Each unit's strong own onsets as impulses of one total weight, so a busy
// part (a bass with 900 onsets) does not own the sum; then a Gaussian.
std::vector<double> pulse_train(const std::vector<UnitFeatures>& units, double rate, std::int64_t frames,
                                bool percussive_only, std::size_t& strong) {
    const std::size_t n = std::size_t(double(frames) / rate * kFps) + 2;
    std::vector<double> e(n, 0.0);
    strong = 0;
    for (const UnitFeatures& u : units) {
        if (percussive_only && u.perc < kLivePercShare) continue;
        std::vector<float> w;
        const std::vector<double> t = strong_own(u.onsets, rate, &w);
        if (t.size() < 8) continue;
        strong += t.size();
        for (std::size_t k = 0; k < t.size(); ++k) {
            const std::size_t i = std::size_t(std::max(0.0, t[k] / rate * kFps));
            if (i < n) e[i] += kUnitWeight * double(w[k]) / double(t.size());
        }
    }
    std::vector<double> g(2 * kSmoothRadius + 1);
    for (int k = -kSmoothRadius; k <= kSmoothRadius; ++k) g[std::size_t(k + kSmoothRadius)] = std::exp(-0.5 * (k / kSmoothSigma) * (k / kSmoothSigma));
    std::vector<double> s(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (int k = -kSmoothRadius; k <= kSmoothRadius; ++k) {
            const std::int64_t j = std::int64_t(i) + k;
            if (j >= 0 && j < std::int64_t(n)) s[i] += e[std::size_t(j)] * g[std::size_t(k + kSmoothRadius)];
        }
    return s;
}

// Normalised autocorrelation of the mean-removed train, lags 0..max_lag.
std::vector<double> autocorrelation(const std::vector<double>& s, std::size_t max_lag) {
    double mean = 0.0;
    for (double v : s) mean += v;
    mean /= double(std::max<std::size_t>(1, s.size()));
    std::vector<double> x(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) x[i] = s[i] - mean;
    std::vector<double> ac(max_lag + 2, 0.0);
    for (std::size_t L = 0; L < ac.size() && L < x.size(); ++L)
        for (std::size_t i = L; i < x.size(); ++i) ac[L] += x[i] * x[i - L];
    if (!(ac[0] > 0.0)) return {};
    const double a0 = ac[0];
    for (double& v : ac) v /= a0;
    return ac;
}

double at_lag(const std::vector<double>& ac, double lag) {
    const std::size_t i = std::size_t(lag);
    if (i + 1 >= ac.size()) return 0.0;
    const double f = lag - double(i);
    return (1.0 - f) * ac[i] + f * ac[i + 1];
}

// The comb's best tempo under the preference; `raw` receives its comb
// score before the preference (0..1.75).
double comb_tempo(const std::vector<double>& ac, double& raw) {
    double best = 0.0, best_score = -1.0;
    raw = 0.0;
    for (double bpm = kMinBpm; bpm <= kMaxBpm + 1e-9; bpm += kBpmStep) {
        const double lag = 60.0 * kFps / bpm;
        const double comb = at_lag(ac, lag) + 0.5 * at_lag(ac, 2.0 * lag) + 0.25 * at_lag(ac, 4.0 * lag);
        const double oct = std::log2(bpm / kPreferredBpm) / kPreferenceOctaves;
        const double score = comb * std::exp(-0.5 * oct * oct);
        if (score > best_score) best_score = score, best = bpm, raw = comb;
    }
    return best;
}

// Ellis (2007): best path of beats through the train, each step scored by
// the train and penalised by log(step / period) squared.
std::vector<double> dp_beats(const std::vector<double>& e, double bpm) {
    const double period = 60.0 * kFps / bpm;
    const std::size_t n = e.size();
    const std::size_t lo = std::size_t(std::lround(period / 2.0)), hi = std::size_t(std::lround(period * 2.0));
    if (n <= hi + 1 || lo < 1) return {};
    std::vector<double> score(e);
    std::vector<std::int64_t> back(n, -1);
    for (std::size_t i = hi; i < n; ++i) {
        double best = -std::numeric_limits<double>::infinity();
        std::int64_t arg = -1;
        for (std::size_t j = i - hi; j < i - lo; ++j) {
            const double r = std::log(double(i - j) / period);
            const double c = score[j] - kTransitionWeight * r * r;
            if (c > best) best = c, arg = std::int64_t(j);
        }
        score[i] = e[i] + best;
        back[i] = arg;
    }
    std::size_t end = n - hi;
    for (std::size_t i = n - hi; i < n; ++i)
        if (score[i] > score[end]) end = i;
    std::vector<double> out;
    for (std::int64_t i = std::int64_t(end); i >= 0; i = back[std::size_t(i)]) out.push_back(double(i));
    std::reverse(out.begin(), out.end());
    return out;
}

double nearest(const std::vector<double>& sorted, double x) {
    auto it = std::lower_bound(sorted.begin(), sorted.end(), x);
    double d = std::numeric_limits<double>::infinity();
    if (it != sorted.end()) d = std::min(d, std::fabs(*it - x));
    if (it != sorted.begin()) d = std::min(d, std::fabs(*(it - 1) - x));
    return d;
}

}  // namespace

bool live_tempo_source(const std::vector<UnitFeatures>& units, double rate, std::int64_t frames, TempoSource& out) {
    out = TempoSource{};
    if (!(rate > 0.0) || frames <= 0) return false;
    // The kit alone when there is one: with the guitars in the train the
    // beats lost the kit (on-beat scatter of every kit mic over 28 ms,
    // measured); else every unit.
    std::size_t strong = 0;
    std::vector<double> e = pulse_train(units, rate, frames, true, strong);
    if (strong < 8) e = pulse_train(units, rate, frames, false, strong);
    if (strong < 8) return false;
    const std::vector<double> ac = autocorrelation(e, std::size_t(std::ceil(4.0 * 60.0 * kFps / kMinBpm)) + 1);
    if (ac.empty()) return false;
    double raw = 0.0;
    const double bpm = comb_tempo(ac, raw);
    const std::vector<double> b = dp_beats(e, bpm);
    if (b.size() < 4) return false;
    out.bpm = bpm;
    out.confidence = std::clamp(raw / 1.75, 0.0, 1.0);
    out.strong = strong;
    for (double x : b) out.beats.push_back(x / kFps * rate);
    return true;
}

std::vector<Target> beat_heads(const std::vector<Target>& merged, const std::vector<double>& beats, double rate) {
    std::vector<Target> out;
    const double reach = ms_to_frames(rate, kOnBeatMs);
    for (double b : smoothed_beats(beats)) {
        const Target* best = nullptr;
        auto it = std::lower_bound(merged.begin(), merged.end(), b - reach, [](const Target& t, double v) { return t.at < v; });
        for (; it != merged.end() && it->at <= b + reach; ++it)
            if (!best || it->strength > best->strength) best = &*it;
        if (best && (out.empty() || best->at > out.back().at)) out.push_back({best->at, 1.0f});
    }
    return out;
}

double on_beat_spread_ms(const std::vector<Onset>& onsets, const std::vector<double>& beats, double rate,
                         std::size_t* near) {
    if (near) *near = 0;
    if (beats.size() < 2) return std::numeric_limits<double>::infinity();
    const std::vector<double> sb = smoothed_beats(beats);
    const double reach = ms_to_frames(rate, kOnBeatMs);
    std::vector<double> d;
    for (double p : strong_own(onsets, rate)) {
        auto it = std::lower_bound(sb.begin(), sb.end(), p);
        double best = std::numeric_limits<double>::infinity();
        if (it != sb.end()) best = *it - p;
        if (it != sb.begin() && std::fabs(*(it - 1) - p) < std::fabs(best)) best = *(it - 1) - p;
        if (std::fabs(best) < reach) d.push_back(-best);
    }
    if (near) *near = d.size();
    if (d.size() < 8) return std::numeric_limits<double>::infinity();
    const double med = median_of(d);
    for (double& x : d) x = std::fabs(x - med);
    return 1000.0 * 1.4826 * median_of(d) / rate;
}

bool live_reference(const std::vector<UnitFeatures>& units, const std::vector<double>& beats, double rate,
                    LiveReference& out, std::string& error) {
    out = LiveReference{};
    double best = -1.0;
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (units[i].perc < kLivePercShare) continue;
        std::size_t near = 0;
        const double spread = on_beat_spread_ms(units[i].onsets, beats, rate, &near);
        if (!(spread <= kLiveSpreadMs)) continue;
        out.backbone.push_back(i);
        const double score = double(near) / std::max(1.0, spread);
        if (score > best) best = score, out.reference = i;
    }
    if (out.backbone.empty()) {
        error = "sync-tracks: no track is steady enough to follow";
        return false;
    }
    std::vector<double> all;
    for (std::size_t i : out.backbone)
        for (double p : strong_own(units[i].onsets, rate)) all.push_back(p);
    std::sort(all.begin(), all.end());
    std::size_t hit = 0;
    for (double b : beats) hit += nearest(all, b) < ms_to_frames(rate, 30.0);
    out.cover = beats.empty() ? 0.0 : double(hit) / double(beats.size());
    if (out.cover < kLiveCover) {
        error = "sync-tracks: no track is steady enough to follow";
        return false;
    }
    return true;
}

std::vector<Target> backbone_targets(const std::vector<UnitFeatures>& units, const std::vector<std::size_t>& backbone,
                                     double rate) {
    std::vector<Target> all;
    for (std::size_t i : backbone)
        for (const Onset& o : units[i].onsets)
            if (!o.foreign && !o.beating) all.push_back({o.peak, o.strength});
    std::sort(all.begin(), all.end(), [](const Target& a, const Target& b) { return a.at < b.at; });
    std::vector<Target> out;
    const double merge = ms_to_frames(rate, kMergeMs);
    for (const Target& t : all) {
        if (!out.empty() && t.at - out.back().at < merge) {
            if (t.strength > out.back().strength) out.back() = t;
            continue;
        }
        out.push_back(t);
    }
    return out;
}

}  // namespace sonora::analyze::synctracks
