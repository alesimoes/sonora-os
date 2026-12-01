// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/guitar_heads.h"

#include <algorithm>
#include <cmath>

#include "synctracks/guitar_curves.h"

namespace sonora::analyze::synctracks {

namespace {

// 3.2: a pick reaches 6 dB over the band's maximum 2 to 40 ms before.
constexpr double kPickDb = 6.0;
constexpr double kRefFrom = 0.002, kRefTo = 0.040;
// 3.6 / 4: one head per 60 ms; picks closer than 20 ms to the previous
// string continue a strum (a 40 ms spread over six strings is 8 ms apart).
constexpr double kMergeSeconds = 0.060, kChainSeconds = 0.020;
constexpr double kStrumFloorDb = 3.0;
// 3.4 [hypothesis, the scenarios settle it]: a pitch-class profile change
// of 0.2 (1 - cos) is a new grip or note; one per 150 ms.
constexpr double kChangeMin = 0.2, kChangeSpacing = 0.150;
constexpr double kXfNear = 0.030, kAttackNear = 0.040;
// 3.2 palm mute: the band 40..80 ms after is 10 dB under 0..10 ms, the full
// band within 6 dB.
constexpr double kMuteDropDb = 10.0, kMuteLevelDb = 6.0;
// The timing figures of section 2: an XF-fixed change is timed on the full
// band (the design's 6 ms for full-band positions); a change with nothing
// sharp in it gets 12 ms, so the fit never corrects inside 2 sigma of it.
constexpr double kSigmaXf = 0.006, kSigmaChroma = 0.012;

std::vector<float> pick_evidence(const std::vector<float>& b, int from, int to) {
    std::vector<float> pt(b.size(), 0.0f);
    for (std::size_t t = std::size_t(to); t < b.size(); ++t) {
        float ref = b[t - std::size_t(from)];
        for (int j = from + 1; j <= to; ++j) ref = std::max(ref, b[t - std::size_t(j)]);
        pt[t] = std::max(0.0f, b[t] - ref);
    }
    return pt;
}

// Local maxima of `v` over +-half frames reaching `min`.
std::vector<int> peaks(const std::vector<float>& v, int half, float min) {
    std::vector<int> out;
    const int n = int(v.size());
    for (int t = 1; t + 1 < n; ++t) {
        const float x = v[std::size_t(t)];
        if (x < min) continue;
        bool top = true;
        for (int d = 1; d <= half && top; ++d) {
            if (t - d >= 0 && v[std::size_t(t - d)] >= x) top = false;
            if (t + d < n && v[std::size_t(t + d)] > x) top = false;
        }
        if (top) out.push_back(t);
    }
    return out;
}

// XF less its +-150 ms mean, rectified, against median + 4 MAD of the
// signed residual (3.1: candidates are taken down to 4 MAD, since evidence
// decides).
std::vector<int> xf_candidates(const std::vector<float>& xf, double frame_rate) {
    const std::size_t n = xf.size();
    const std::size_t half = std::max<std::size_t>(2, std::size_t(0.15 * frame_rate));
    std::vector<double> cum(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) cum[i + 1] = cum[i] + xf[i];
    std::vector<float> res(n), pos(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t a = i > half ? i - half : 0, b = std::min(n, i + half + 1);
        res[i] = float(xf[i] - (cum[b] - cum[a]) / double(b - a));
        pos[i] = std::max(0.0f, res[i]);
    }
    std::vector<float> tmp(res);
    std::nth_element(tmp.begin(), tmp.begin() + std::ptrdiff_t(n / 2), tmp.end());
    const float med = tmp[n / 2];
    for (float& v : tmp) v = std::fabs(v - med);
    std::nth_element(tmp.begin(), tmp.begin() + std::ptrdiff_t(n / 2), tmp.end());
    const float gate = std::max(1e-6f, med + 4.0f * tmp[n / 2]);
    return peaks(pos, std::max(2, int(0.03 * frame_rate)), gate);
}

// Where `v` crosses half its rise from the minimum of the `near` frames
// before t to v[t], interpolated, in frames.
double half_rise(const std::vector<float>& v, int t, int near) {
    const int from = std::max(0, t - near);
    float base = v[std::size_t(t)];
    for (int k = from; k <= t; ++k) base = std::min(base, v[std::size_t(k)]);
    const double level = base + 0.5 * (double(v[std::size_t(t)]) - base);
    for (int k = t; k > from; --k) {
        const double lo = v[std::size_t(k - 1)], hi = v[std::size_t(k)];
        if (lo < level && hi >= level) return double(k - 1) + (level - lo) / (hi - lo);
    }
    return double(t);
}

struct Head {
    double frame = 0.0;  // detection frames, fractional
    float strength = 0.0f;
    float sigma_s = 0.0f;
    bool high_band = false;
    HeadInfo info;
};

bool muted_at(const GuitarCurves& c, int t, double fr) {
    const auto mean = [&](const std::vector<float>& v, double a, double b) {
        const int i0 = std::max(0, t + int(a * fr)), i1 = std::min(int(v.size()), t + int(b * fr));
        double s = 0.0;
        for (int i = i0; i < i1; ++i) s += v[std::size_t(i)];
        return i1 > i0 ? s / (i1 - i0) : 0.0;
    };
    const double b0 = mean(c.band_db, 0.0, 0.010), b1 = mean(c.band_db, 0.040, 0.080);
    const double l0 = mean(c.level_db, 0.0, 0.010), l1 = mean(c.level_db, 0.040, 0.080);
    return b0 - b1 >= kMuteDropDb && std::fabs(l0 - l1) <= kMuteLevelDb;
}

// Picks: PT peaks, merged into strums whose head is the first string.
std::vector<Head> attacks(const GuitarCurves& c, const std::vector<float>& pt, const std::vector<int>& xf_peaks, double fr) {
    std::vector<Head> out;
    const int merge = int(kMergeSeconds * fr), chain = int(kChainSeconds * fr);
    const std::vector<int> pk = peaks(pt, std::max(2, int(0.005 * fr)), float(kStrumFloorDb));
    std::size_t i = 0;
    while (i < pk.size()) {
        // a strum: consecutive string picks no more than `chain` apart
        std::size_t j = i;
        float best = pt[std::size_t(pk[i])];
        while (j + 1 < pk.size() && pk[j + 1] - pk[j] <= chain && pk[j + 1] - pk[i] <= merge) best = std::max(best, pt[std::size_t(pk[++j])]);
        // 3.2 under high gain the band rises less (GG3 printed a median of
        // 3.3 dB): a pick of 3 dB counts when an XF peak stands within 4 ms.
        bool xf_near = false;
        for (int x : xf_peaks) xf_near = xf_near || std::abs(x - pk[i]) <= std::max(1, int(0.004 * fr));
        if (best >= kPickDb) {  // the XF-near rule is printed off: it cost G11 precision 1.00 -> 0.44
            (void)xf_near;
            Head h;
            const int first = pk[i];
            h.frame = half_rise(c.band_db, first, std::max(2, int(0.004 * fr)));
            const double q = std::clamp((double(best) - 3.0) / 9.0, 0.0, 1.0);
            h.strength = float(0.3 + 0.7 * q);
            h.high_band = true;
            h.info.flags = kHeadAttack;
            if (j > i) {
                h.info.flags |= kHeadStrum;
                h.info.spread_ms = float(1000.0 * (pk[j] - pk[i]) / fr);
            }
            if (muted_at(c, first, fr)) h.info.flags |= kHeadMuted;
            out.push_back(h);
        }
        i = j + 1;
    }
    return out;
}

// Chroma changes: an attack within 40 ms takes the flag; else an XF peak
// within 30 ms times it; else the change's own frame, with a wide sigma.
void chord_changes(const GuitarCurves& c, const std::vector<int>& xf_peaks, double rate, double fr, std::vector<Head>& heads) {
    if (c.change.empty()) return;
    const double cfr = c.change_at.size() > 1 ? rate / (c.change_at[1] - c.change_at[0]) : 1.0;
    const std::vector<int> ch = peaks(c.change, std::max(2, int(kChangeSpacing * cfr)), float(kChangeMin));
    const std::size_t n_attacks = heads.size();
    for (int k : ch) {
        const double at = c.change_at[std::size_t(k)] / rate * fr - 0.5 * (rate / fr) * 0.0;  // detection frames
        const double centre_frame = (c.change_at[std::size_t(k)] - 0.0) / (rate / fr);
        (void)at;
        Head* near = nullptr;
        for (std::size_t a = 0; a < n_attacks; ++a)
            if (std::fabs(heads[a].frame - centre_frame) <= kAttackNear * fr && (!near || std::fabs(heads[a].frame - centre_frame) < std::fabs(near->frame - centre_frame)))
                near = &heads[a];
        if (near) {
            near->info.flags |= kHeadChordChange;
            continue;
        }
        const float s = float(std::min(1.0, 0.3 + double(c.change[std::size_t(k)])));
        Head h;
        h.strength = s;
        h.info.flags = kHeadChordChange;
        int best = -1;
        for (int x : xf_peaks)
            if (std::fabs(x - centre_frame) <= kXfNear * fr && (best < 0 || c.xf[std::size_t(x)] > c.xf[std::size_t(best)])) best = x;
        if (best >= 0) {
            h.frame = half_rise(c.xf, best, std::max(2, int(0.008 * fr)));
            h.sigma_s = float(kSigmaXf);
        } else {
            h.frame = centre_frame;
            h.sigma_s = float(kSigmaChroma);
        }
        heads.push_back(h);
    }
}

}  // namespace

bool guitar_heads(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                  std::vector<Onset>& out, std::vector<HeadInfo>& info) {
    out.clear();
    info.clear();
    GuitarCurves c;
    if (!guitar_curves(members, rate, cancel, c)) return false;
    if (c.xf.size() < 3) return true;
    const FluxParams fp = flux_params(rate);
    const double fr = rate / fp.hop;
    const std::vector<float> pt = pick_evidence(c.band_db, std::max(1, int(std::lround(kRefFrom * fr))),
                                                std::max(2, int(std::lround(kRefTo * fr))));
    const std::vector<int> xfp = xf_candidates(c.xf, fr);
    std::vector<Head> heads = attacks(c, pt, xfp, fr);
    chord_changes(c, xfp, rate, fr, heads);
    std::sort(heads.begin(), heads.end(), [](const Head& a, const Head& b) { return a.frame < b.frame; });
    for (const Head& h : heads) {
        Onset o;
        // The frame's centre names it (onsets.cpp): frame * hop + window / 2.
        o.peak = h.frame * fp.hop + 0.5 * fp.window;
        o.strength = std::min(1.0f, h.strength);
        o.high_band = h.high_band;
        o.start = o.peak - rate * 0.005;
        o.end = o.peak + rate * 0.005;
        o.sigma = float(rate * (h.high_band ? 0.003 : std::max(double(h.sigma_s), kSigmaXf)));
        out.push_back(o);
        HeadInfo hi = h.info;
        if (!h.high_band) hi.spread_ms = -float(1000.0 * h.sigma_s);  // carried to apply_head_info
        info.push_back(hi);
    }
    return true;
}

void apply_head_info(const std::vector<HeadInfo>& info, double rate, std::vector<Onset>& onsets) {
    for (std::size_t i = 0; i < onsets.size() && i < info.size(); ++i) {
        Onset& o = onsets[i];
        const HeadInfo& h = info[i];
        if (h.flags & kHeadAttack) {
            o.transient = true;
            // a join must not start inside the strum's later strings
            if (h.spread_ms > 0.0f) o.end = std::max(o.end, o.peak + rate * (h.spread_ms + 3.0) / 1000.0);
        } else {
            o.transient = false;
            o.sigma = std::max(o.sigma, float(rate * -h.spread_ms / 1000.0));
        }
    }
}

}  // namespace sonora::analyze::synctracks
