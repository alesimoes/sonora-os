// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/joins.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Signal {
    const std::vector<float>& x;
    double at(std::int64_t i) const { return i >= 0 && i < std::int64_t(x.size()) ? x[std::size_t(i)] : 0.0; }
    double rms(std::int64_t a, std::int64_t b) const {
        double e = 0.0;
        for (std::int64_t i = a; i < b; ++i) e += at(i) * at(i);
        return b > a ? std::sqrt(e / double(b - a)) : 0.0;
    }
};

std::int64_t ms(double rate, double m) { return std::int64_t(std::llround(rate * m / 1000.0)); }

double ncc(const Signal& s, std::int64_t j, std::int64_t dA, std::int64_t dB, std::int64_t half) {
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (std::int64_t i = -half; i < half; ++i) {
        const double a = s.at(j + i - dA), b = s.at(j + i - dB);
        ab += a * b;
        aa += a * a;
        bb += b * b;
    }
    if (aa < 1e-12 && bb < 1e-12) return 1.0;  // silence meets silence cleanly
    return ab / std::sqrt(std::max(aa * bb, 1e-24));
}

bool same_slope(const Signal& s, std::int64_t j, std::int64_t dA, std::int64_t dB) {
    const double a = s.at(j - dA) - s.at(j - dA - 1), b = s.at(j - dB) - s.at(j - dB - 1);
    return (a >= 0.0) == (b >= 0.0);
}

double beat_bonus(const JoinContext& c, double o) {
    if (!c.beats || c.beats->empty()) return 1.0;
    const auto& b = *c.beats;
    auto it = std::lower_bound(b.begin(), b.end(), std::int64_t(o));
    double best = 1e18;
    std::size_t idx = 0;
    for (auto k : {it - b.begin() - 1, it - b.begin()}) {
        if (k < 0 || std::size_t(k) >= b.size()) continue;
        const double d = std::fabs(double(b[std::size_t(k)]) - o);
        if (d < best) best = d, idx = std::size_t(k);
    }
    if (best > double(ms(c.rate, 20.0))) return 1.0;
    return idx % std::size_t(std::max(1, c.beats_per_bar)) == 0 ? 2.25 : 1.5;
}

struct Candidate {
    double frame = 0.0;
    double score = 0.0;
};

// J and the crossfade for one incoming onset at `o`; false when it leaves
// no room.
bool try_onset(const JoinContext& c, const Signal& s, double o, double prev, double strength, std::int64_t dA,
               std::int64_t dB, SyncJoin& out) {
    const double r = c.rate;
    const std::int64_t lo_d = std::min(dA, dB), hi_d = std::max(dA, dB);
    // Neither side may sound the attack before J + crossfade/2.
    const std::int64_t attack = std::int64_t(std::floor(o)) + lo_d - ms(r, 1.0);
    // Nor may the crossfade reach back over the previous attack.
    const std::int64_t floor_ = std::int64_t(std::ceil(prev)) + hi_d + ms(r, 1.0);
    const std::int64_t j_hi = std::int64_t(std::floor(o)) + lo_d - ms(r, 2.0);
    const std::int64_t j_lo = std::max(std::int64_t(std::floor(o)) + lo_d - ms(r, 30.0), floor_ + ms(r, 1.5));
    if (j_hi <= j_lo) return false;
    const bool transient =
        strength >= 0.5 && s.rms(std::int64_t(o) - ms(r, 20.0), std::int64_t(o)) <
                               0.35 * s.rms(std::int64_t(o), std::int64_t(o) + ms(r, 20.0));
    const std::int64_t half = ms(r, 5.0);
    auto room = [&](std::int64_t j) { return 2 * std::min(attack - j, j - floor_); };
    auto score = [&](std::int64_t j) {
        double v = ncc(s, j, dA, dB, half) + (same_slope(s, j, dA, dB) ? 0.05 : 0.0);
        if (!transient) v += 0.1 * std::min(1.0, double(room(j)) / double(ms(r, 40.0)));
        return v;
    };
    // Coarse then fine: the score is smooth over a few frames.
    const std::int64_t step = std::max<std::int64_t>(1, ms(r, 0.1));
    std::int64_t best = j_lo;
    double bs = -1e9;
    for (std::int64_t j = j_lo; j <= j_hi; j += step)
        if (const double v = score(j); v > bs) bs = v, best = j;
    for (std::int64_t j = std::max(j_lo, best - step); j <= std::min(j_hi, best + step); ++j)
        if (const double v = score(j); v > bs) bs = v, best = j;
    // In phase over 10 ms: a long equal-gain crossfade. Otherwise the two
    // sides are one steady tone shifted against itself, and no J changes
    // that, so the join becomes a short splice where the waveforms agree
    // over 1.5 ms in value and slope (a zero-crossing splice). That stays
    // short enough that the phase change never shows as a dip.
    const bool in_phase = ncc(s, best, dA, dB, half) >= 0.7;
    if (!in_phase && !transient) {
        const std::int64_t short_half = std::max<std::int64_t>(2, ms(r, 0.75));
        double bv = -1e9;
        const std::int64_t from = best;
        for (std::int64_t j = j_lo; j <= j_hi; ++j) {
            if (room(j) < ms(r, 4.0)) continue;
            const double v = ncc(s, j, dA, dB, short_half) + (same_slope(s, j, dA, dB) ? 0.2 : 0.0) -
                             0.02 * std::fabs(double(j - from)) / double(ms(r, 1.0));
            if (v > bv) bv = v, best = j;
        }
    }
    const std::int64_t space = room(best);
    if (space < ms(r, 3.0)) return false;
    std::int64_t xf = 0;
    if (transient) xf = std::min(space, ms(r, 8.0));
    else if (in_phase) xf = std::min(space, ms(r, 60.0));
    else xf = std::min(space, ms(r, 4.0));
    out.at = best;
    out.left_offset = dA;
    out.right_offset = dB;
    out.crossfade = std::max<std::int64_t>(1, xf);
    out.transient = transient;
    out.shape = in_phase || !transient ? SyncFade::linear : SyncFade::equal_power;
    return true;
}

}  // namespace

bool plan_join(const JoinContext& c, double gap_lo, double gap_hi, std::int64_t dA, std::int64_t dB,
               SyncJoin& out) {
    const Signal s{*c.audio};
    const auto& on = *c.onsets;
    std::vector<Candidate> cands;
    for (const Onset& o : on)
        if (o.frame > gap_lo && o.frame <= gap_hi) cands.push_back({o.frame, o.strength * beat_bonus(c, o.frame)});
    std::stable_sort(cands.begin(), cands.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    for (const Candidate& k : cands) {
        double prev = 0.0, strength = 0.0;
        for (const Onset& o : on) {
            if (o.frame < k.frame) prev = o.frame;
            if (o.frame == k.frame) strength = o.strength;
        }
        if (try_onset(c, s, k.frame, prev, strength, dA, dB, out)) {
            measure_join(*c.audio, c.rate, out);
            return true;
        }
    }
    return false;
}

void measure_join(const std::vector<float>& x, double rate, SyncJoin& j) {
    const Signal s{x};
    const std::int64_t a0 = j.at - j.crossfade / 2, a1 = a0 + j.crossfade;
    auto gains = [&](std::int64_t t, double& ga, double& gb) {
        const double u = std::clamp(double(t - a0) / double(std::max<std::int64_t>(1, j.crossfade)), 0.0, 1.0);
        if (j.shape == SyncFade::linear) ga = 1.0 - u, gb = u;
        else ga = std::cos(0.5 * kPi * u), gb = std::sin(0.5 * kPi * u);
    };
    auto out_at = [&](std::int64_t t) { return s.at(t - j.left_offset); };
    auto in_at = [&](std::int64_t t) { return s.at(t - j.right_offset); };
    auto y = [&](std::int64_t t) {
        double ga = 0.0, gb = 0.0;
        gains(t, ga, gb);
        return ga * out_at(t) + gb * in_at(t);
    };
    // 20 ms windows: shorter ones read a bass cycle's phase as a level change.
    const std::int64_t w = std::max<std::int64_t>(4, ms(rate, 20.0)), hop = std::max<std::int64_t>(1, w / 4);
    double worst = 0.0;
    for (std::int64_t t = a0 - w; t + w <= a1 + w; t += hop) {
        double ey = 0.0, ea = 0.0, eb = 0.0;
        for (std::int64_t i = t; i < t + w; ++i) {
            ey += y(i) * y(i);
            ea += out_at(i) * out_at(i);
            eb += in_at(i) * in_at(i);
        }
        const double u = std::clamp(double(t + w / 2 - a0) / double(std::max<std::int64_t>(1, j.crossfade)), 0.0, 1.0);
        const double expect = std::sqrt(((1.0 - u) * ea + u * eb) / double(w));
        if (expect < 1e-5) continue;
        worst = std::max(worst, std::fabs(20.0 * std::log10(std::max(std::sqrt(ey / double(w)), 1e-9) / expect)));
    }
    j.level_db = worst;
    double step_y = 0.0, step_ab = 1e-9;
    for (std::int64_t t = a0 - ms(rate, 1.0); t <= a1 + ms(rate, 1.0); ++t) {
        step_y = std::max(step_y, std::fabs(y(t) - y(t - 1)));
        step_ab = std::max({step_ab, std::fabs(out_at(t) - out_at(t - 1)), std::fabs(in_at(t) - in_at(t - 1))});
    }
    j.jump = step_ab > 1e-6 ? step_y / step_ab : 0.0;
}

}  // namespace sonora::analyze::synctracks
