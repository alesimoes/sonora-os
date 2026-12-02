// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/guitar_unit.h"
#include "synctracks/guitar_zones.h"

#include <algorithm>
#include <cmath>

#include "synctracks/guitar_curves.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSilentMs = 9e-10;    // (3e-5)^2: the detector's silence rule, as mean square
constexpr double kDbFloor = -140.0;
// 0.3: high gain holds its level between notes (P50 within 6 dB of P95);
// a kit, a click or a clean ringing guitar falls 9 dB or more.
constexpr double kCompressedDb = -6.0, kLowShareMax = 0.5, kMinSeconds = 2.0;
constexpr double kLowHz = 300.0;
// 0.4 repair 1.
constexpr double kFloorTrust = 20.0, kOnAboveFloor = 12.0, kOnUnderP90 = 30.0, kOffAboveFloor = 6.0;
constexpr double kOffSeconds = 0.150, kAfterPeak = 0.060, kGapBefore = 0.020;
// 0.4 repair 3.
constexpr double kClusterFloor = 0.15, kStringFloor = 0.35;
constexpr double kBridge = 0.008, kBefore = 0.060, kAfter = 0.045, kEndAfterLast = 0.005;
// 0.4 repair 1, second part (called for by M-G13): a weak onset needs support.
constexpr float kSupportBelow = 0.5f;
constexpr double kSupportRiseDb = 3.0, kSupportWindow = 0.020;
// 0.4 repair 2.
constexpr double kChangeMin = 0.2, kChangeSpacing = 0.150, kChangeNear = 0.040;

double percentile(std::vector<float> v, double p) {
    if (v.empty()) return kDbFloor;
    const std::size_t k = std::size_t(std::lround(p * double(v.size() - 1)));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return v[k];
}

// RBJ cookbook low-pass, Butterworth Q, run twice (24 dB/octave).
struct Lowpass {
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    Lowpass(double fc, double rate) {
        const double w = 2.0 * kPi * fc / rate, al = std::sin(w) / std::sqrt(2.0), c = std::cos(w), a0 = 1.0 + al;
        b0 = b2 = (1.0 - c) / 2.0 / a0;
        b1 = (1.0 - c) / a0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - al) / a0;
    }
    double run(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = x, y2 = y1, y1 = y;
        return y;
    }
};

double low_share(const std::vector<const std::vector<float>*>& members, double rate) {
    double lo = 0.0, all = 0.0;
    for (const auto* m : members) {
        Lowpass a(kLowHz, rate), b(kLowHz, rate);
        for (float x : *m) {
            const double y = b.run(a.run(x));
            lo += y * y;
            all += double(x) * x;
        }
    }
    return all > 0.0 ? lo / all : 0.0;
}

// Repair 1: drops the onsets with no active frame in the 60 ms after the peak.
void drop_idle(const GuitarState& gs, double rate, std::vector<Onset>& onsets) {
    if (!gs.activity.trusted) return;
    onsets.erase(std::remove_if(onsets.begin(), onsets.end(),
                                [&](const Onset& o) {
                                    return !active_after(gs.activity, gs.level_hop, o.peak, o.peak + kAfterPeak * rate);
                                }),
                 onsets.end());
}

struct Cluster {
    int a = 0, b = 0, first = -1, last = -1;
};

Cluster cluster_at(const std::vector<float>& r, int t, double frame_rate) {
    Cluster c;
    const int n = int(r.size());
    const float rt = r[std::size_t(t)];
    const int bridge = std::max(1, int(std::lround(kBridge * frame_rate)));
    const int lo = std::max(1, t - int(std::lround(kBefore * frame_rate)));
    const int hi = std::min(n - 2, t + int(std::lround(kAfter * frame_rate)));
    c.a = c.b = t;
    for (int k = t - 1, miss = 0; k >= lo; --k) {
        if (r[std::size_t(k)] >= kClusterFloor * rt) c.a = k, miss = 0;
        else if (++miss > bridge) break;
    }
    for (int k = t + 1, miss = 0; k <= hi; ++k) {
        if (r[std::size_t(k)] >= kClusterFloor * rt) c.b = k, miss = 0;
        else if (++miss > bridge) break;
    }
    for (int k = std::max(1, c.a); k <= std::min(n - 2, c.b); ++k) {
        const float v = r[std::size_t(k)];
        if (v < kStringFloor * rt || v < r[std::size_t(k - 1)] || v < r[std::size_t(k + 1)]) continue;
        if (c.first < 0) c.first = k;
        c.last = k;
    }
    return c;
}

// Repair 3: a strum's head is its first string; overlapping clusters are one onset.
void first_string(GuitarState& gs, double rate, std::vector<Onset>& onsets) {
    const std::vector<float>& r = gs.placer.residual();
    const double hop = gs.placer.hop(), frame_rate = rate / hop;
    std::vector<Onset> out;
    std::vector<Cluster> kept;
    for (Onset o : onsets) {
        const int t = gs.placer.frame_of(o.peak);
        Cluster c;
        if (t > 0 && std::size_t(t) + 1 < r.size() && r[std::size_t(t)] > 0.0f) c = cluster_at(r, t, frame_rate);
        if (c.first >= 0 && c.first < t) {
            const float strength = o.strength;
            gs.placer.place(c.first, o);
            o.strength = strength;
        }
        if (!kept.empty() && c.first >= 0 && kept.back().first >= 0 && c.a <= kept.back().b) {
            Cluster& k = kept.back();
            k.b = std::max(k.b, c.b);
            k.last = std::max(k.last, c.last);
            out.back().strength = std::max(out.back().strength, o.strength);
            continue;
        }
        out.push_back(o);
        kept.push_back(c);
    }
    onsets.swap(out);
    gs.last.assign(onsets.size(), -1.0);
    gs.spread.assign(onsets.size(), 0.0);
    const double half = 0.5 * flux_params(rate).window;
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (kept[i].first < 0 || kept[i].last <= kept[i].first) continue;
        gs.last[i] = kept[i].last * hop + half;
        gs.spread[i] = (kept[i].last - kept[i].first) * hop;
    }
}

int local_max_near(const std::vector<float>& r, int from, int to) {
    int best = -1;
    for (int k = std::max(1, from); k <= std::min(int(r.size()) - 2, to); ++k) {
        const float v = r[std::size_t(k)];
        if (v <= 0.0f || v < r[std::size_t(k - 1)] || v < r[std::size_t(k + 1)]) continue;
        if (best < 0 || v > r[std::size_t(best)]) best = k;
    }
    return best;
}

// Repair 2: an onset near a chroma peak takes the flag; otherwise a head is added.
void harmonic_changes(const GuitarState& gs, double rate, const std::vector<std::pair<double, float>>& peaks,
                      std::vector<Onset>& onsets) {
    const double near = kChangeNear * rate;
    const std::vector<float>& r = gs.placer.residual();
    const double hop = gs.placer.hop(), half = 0.5 * flux_params(rate).window;
    std::vector<Onset> added;
    for (const auto& p : peaks) {
        bool flagged = false;
        for (Onset& o : onsets)
            if (std::fabs(o.peak - p.first) <= near) o.chord_change = flagged = true;
        if (flagged) continue;
        Onset h;
        const int from = int(std::floor((p.first - near - half) / hop)), to = int(std::ceil((p.first + near - half) / hop));
        const int best = gs.placed ? local_max_near(r, from, to) : -1;
        double med = 0.0;
        if (best >= 0) {
            std::vector<float> w(r.begin() + std::max(0, from), r.begin() + std::min(int(r.size()), to + 1));
            med = percentile(w, 0.5);
        }
        if (best >= 0 && r[std::size_t(best)] >= 2.0 * med) {
            h.peak = gs.placer.place_full(best);
            h.sigma = float(0.006 * rate);
        } else {
            h.peak = p.first;
            h.sigma = float(0.012 * rate);
        }
        h.start = h.peak - 0.005 * rate;
        h.end = h.peak + 0.005 * rate;
        h.strength = float(0.3 + 0.7 * std::clamp((double(p.second) - 0.2) / 0.4, 0.0, 1.0));
        h.added = h.chord_change = true;
        added.push_back(h);
    }
    if (added.empty()) return;
    onsets.insert(onsets.end(), added.begin(), added.end());
    std::stable_sort(onsets.begin(), onsets.end(), [](const Onset& a, const Onset& b) { return a.peak < b.peak; });
}

double window_power(const std::vector<const std::vector<float>*>& members, std::int64_t a, std::int64_t b) {
    double e = 0.0;
    for (const auto* m : members)
        for (std::int64_t i = std::max<std::int64_t>(0, a); i < std::min<std::int64_t>(std::int64_t(m->size()), b); ++i)
            e += double((*m)[std::size_t(i)]) * (*m)[std::size_t(i)];
    return e;
}

// M-G13 measured false onsets while the held chord is still 20 to 40 dB over
// the floor (beating read as attacks), so the remedy 0.4 specifies is built:
// an onset under strength 0.5 is kept only with a chroma change within 40 ms
// or a rise of the 20 ms level of at least 3 dB across it.
void require_support(const std::vector<const std::vector<float>*>& members, double rate,
                     const std::vector<std::pair<double, float>>& peaks, std::vector<Onset>& onsets,
                     std::vector<double>& rejected) {
    const std::int64_t w = std::int64_t(std::lround(kSupportWindow * rate));
    const double near = kChangeNear * rate, rise = std::pow(10.0, kSupportRiseDb / 10.0);
    onsets.erase(std::remove_if(onsets.begin(), onsets.end(),
                                [&](const Onset& o) {
                                    if (o.strength >= kSupportBelow) return false;
                                    for (const auto& p : peaks)
                                        if (std::fabs(p.first - o.peak) <= near) return false;
                                    const std::int64_t t = std::int64_t(std::llround(o.peak));
                                    const double before = window_power(members, t - w, t), after = window_power(members, t, t + w);
                                    const bool no = !(after >= rise * before && after > 0.0);
                                    if (no) rejected.push_back(o.peak);  // 00.3: a rejection marks beating
                                    return no;
                                }),
                 onsets.end());
}

}  // namespace

LevelCurve level_curve(const std::vector<const std::vector<float>*>& members, double rate) {
    LevelCurve c;
    const std::size_t hop = std::size_t(std::max(1.0, std::round(0.010 * rate)));
    c.hop = double(hop);
    std::size_t n = 0;
    for (const auto* m : members) n = std::max(n, m->size() / hop);
    std::vector<double> ms(n, 0.0);
    for (const auto* m : members)
        for (std::size_t i = 0; i < n * hop && i < m->size(); ++i) ms[i / hop] += double((*m)[i]) * (*m)[i];
    c.db.resize(n);
    c.silent.resize(n);
    for (std::size_t k = 0; k < n; ++k) {
        const double v = ms[k] / double(hop);
        c.silent[k] = v < kSilentMs;
        c.db[k] = float(v > 0.0 ? std::max(kDbFloor, 10.0 * std::log10(v)) : kDbFloor);
    }
    return c;
}

Compression compression(const LevelCurve& level, const std::vector<const std::vector<float>*>& members, double rate,
                        bool always_low) {
    Compression c;
    // 0.3: over the non-silent frames, or over the active ones once repair
    // 1's floor is trusted (a held chord that sinks into the idle noise is
    // judged by its sounding part, not by fifteen seconds of hiss).
    const Activity act = activity_of(level);
    std::vector<float> l;
    for (std::size_t k = 0; k < level.db.size(); ++k)
        if (!level.silent[k] && (!act.trusted || act.on[k])) l.push_back(level.db[k]);
    c.seconds = double(l.size()) * level.hop / rate;
    if (!l.empty()) c.s_db = percentile(l, 0.50) - percentile(l, 0.95);
    const bool candidate = c.s_db >= kCompressedDb && c.seconds >= kMinSeconds;
    if (candidate || always_low) c.low = low_share(members, rate);
    c.compressed = candidate && c.low < kLowShareMax;
    return c;
}

Activity activity_of(const LevelCurve& level) {
    Activity a;
    a.on.assign(level.db.size(), 1);
    if (level.db.empty()) return a;
    a.floor = float(percentile(level.db, 0.05));
    a.p90 = float(percentile(level.db, 0.90));
    a.trusted = a.floor <= a.p90 - kFloorTrust;
    if (!a.trusted) return a;
    const double on_at = std::max(a.floor + kOnAboveFloor, a.p90 - kOnUnderP90), off_at = a.floor + kOffAboveFloor;
    const std::size_t off_frames = std::size_t(std::lround(kOffSeconds * 1000.0 / 10.0));
    bool on = false;
    std::size_t under = 0;
    for (std::size_t k = 0; k < level.db.size(); ++k) {
        const double v = level.db[k];
        if (v >= on_at) on = true, under = 0;
        else if (on && v < off_at && ++under >= off_frames) {
            on = false;
            for (std::size_t j = k + 1 - under; j < k; ++j) a.on[j] = 0;  // left where the fall began
        } else if (on && v >= off_at) under = 0;
        a.on[k] = on;
    }
    return a;
}

bool active_after(const Activity& a, double hop, double from, double to) {
    const std::int64_t n = std::int64_t(a.on.size());
    for (std::int64_t k = std::max<std::int64_t>(0, std::int64_t(std::floor(from / hop)));
         k < n && double(k) * hop < to; ++k)
        if (a.on[std::size_t(k)]) return true;
    return false;
}

std::vector<std::pair<double, float>> chroma_peaks(const std::vector<float>& change, const std::vector<double>& at,
                                                   double rate) {
    std::vector<std::pair<double, float>> cand, out;
    for (std::size_t t = 1; t + 1 < change.size(); ++t)
        if (change[t] >= kChangeMin && change[t] >= change[t - 1] && change[t] > change[t + 1])
            cand.emplace_back(at[t], change[t]);
    // One per 150 ms, the largest first.
    std::vector<std::size_t> order(cand.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return cand[a].second > cand[b].second; });
    for (std::size_t i : order) {
        bool clear = true;
        for (const auto& o : out) clear = clear && std::fabs(o.first - cand[i].first) >= kChangeSpacing * rate;
        if (clear) out.push_back(cand[i]);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void guitar_before_refine(const std::vector<float>& flux, const std::vector<float>& high, double rate,
                          const LevelCurve& level, std::vector<Onset>& onsets, GuitarState& gs) {
    gs.level_hop = level.hop;
    gs.activity = activity_of(level);
    gs.placed = gs.placer.prepare(flux, high, rate);
    if (gs.which.idle) drop_idle(gs, rate, onsets);
    if (gs.which.first_string && gs.placed) first_string(gs, rate, onsets);
}

bool guitar_after_shape(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                        GuitarState& gs, std::vector<Onset>& onsets) {
    for (std::size_t i = 0; i < onsets.size() && i < gs.last.size(); ++i) {
        if (gs.last[i] < 0.0) continue;
        onsets[i].sigma = float(std::max(double(onsets[i].sigma), gs.spread[i] / 8.0));
        onsets[i].end = std::max(onsets[i].end, gs.last[i] + kEndAfterLast * rate);
    }
    if (gs.activity.trusted)
        for (Onset& o : onsets)
            o.after_gap = !active_after(gs.activity, gs.level_hop, o.peak - kGapBefore * rate, o.peak - gs.level_hop);
    std::vector<double> rejected;
    if (gs.which.support || gs.which.chroma) {
        GuitarCurves c;
        if (!chroma_curves(members, rate, cancel, c)) return false;
        const auto peaks = chroma_peaks(c.change, c.change_at, rate);
        if (gs.which.support) require_support(members, rate, peaks, onsets, rejected);
        if (gs.which.chroma) harmonic_changes(gs, rate, peaks, onsets);
    }
    // Revision 3 (00.3, 00.4): zones, phrases and the cut candidates.
    mark_guitar_onsets(gs.which.zones ? beating_zones(rejected, rate) : std::vector<std::pair<double, double>>{}, gs.activity,
                       gs.level_hop, rate, onsets);
    return true;
}

}  // namespace sonora::analyze::synctracks
