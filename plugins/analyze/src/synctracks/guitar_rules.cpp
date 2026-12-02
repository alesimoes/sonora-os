// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/guitar_rules.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

// 00.4 rule 1. 5 ms around the correlation peak takes the heads that agree
// with it; random pairings (beating survivors included) spread over the
// whole window and do not move the median. 8 inliers and a half share are
// the design's; 1.25 is the median's efficiency against the mean.
constexpr double kInlierMs = 5.0, kMinConstantMs = 3.0;
constexpr std::size_t kMinInliers = 8;
constexpr float kClearPick = 0.5f;

std::string ms_text(double frames, double rate) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f", std::fabs(1000.0 * frames / rate));
    return b;
}

void constant_of(const std::vector<Onset>& on, const std::vector<Target>& targets, const std::vector<Match>& m,
                 const FitSettings& s, GuitarPhrase& p) {
    std::vector<Onset> mine;
    for (const Onset& o : on)
        if (o.phrase == p.phrase) mine.push_back(o);
    const CoarseLag lag = coarse_lag(mine, targets, s.rate, s.max_lag);
    p.l0 = lag.lag;
    p.l0_ok = !lag.beyond && !lag.ambiguous && lag.conf_factor == 1.0 && lag.peak > 0.0;
    std::vector<Match> pm;
    std::vector<double> d, w;
    const double reach = ms_to_frames(s.rate, kInlierMs);
    for (const Match& x : m) {
        if (on[x.onset].phrase != p.phrase) continue;
        pm.push_back(x);
        if (std::fabs(x.delta - p.l0) <= reach) d.push_back(x.delta), w.push_back(x.weight);
    }
    p.matched = pm.size();
    p.inliers = d.size();
    UnitStats st;
    rhythm_test(pm, p.l0, st);
    p.rhythm = follows_reference(st);
    if (d.empty()) return;
    p.c = weighted_median(d, w);
    std::vector<double> dev;
    const double mid = median_of(d);
    for (double x : d) dev.push_back(std::fabs(x - mid));
    p.se = 1.25 * 1.4826 * median_of(dev) / std::sqrt(double(d.size()));
    const double bar = std::max({ms_to_frames(s.rate, kMinConstantMs), effective_tolerance(s), 3.0 * p.se});
    p.known = p.l0_ok && p.inliers >= kMinInliers && 2 * p.inliers >= p.matched && p.rhythm && std::fabs(p.c) >= bar;
}

// Rule 4's reasons, in the order the design lists them.
int reason_rank(const std::string& r) {
    if (r.rfind("sustained", 0) == 0) return 0;
    if (r.rfind("too short", 0) == 0) return 1;
    if (r.rfind("does not follow", 0) == 0) return 2;
    return 3;
}

std::string phrase_reason(const std::vector<Onset>& on, const GuitarPhrase& p, double rate) {
    bool clear = false;
    for (const Onset& o : on) clear = clear || (o.phrase == p.phrase && o.strength >= kClearPick);
    if (!clear || p.beating >= std::max<std::size_t>(1, p.matched)) return p.l0 != 0.0 ? "sustained: no clear note starts (about " + ms_text(p.l0, rate) + " ms)" : "sustained: no clear note starts";
    if (!p.l0_ok || p.inliers < kMinInliers || 2 * p.inliers < p.matched)
        return "too short to be sure (about " + ms_text(p.l0, rate) + " ms)";
    if (!p.rhythm) return "does not follow the reference's rhythm: left alone";
    return "already in time";
}

std::size_t first_match_at(const std::vector<Match>& m, double at) {
    return std::size_t(std::lower_bound(m.begin(), m.end(), at, [](const Match& x, double v) { return x.at < v; }) - m.begin());
}

const Piece& covering(const std::vector<Piece>& fit, double at) {
    std::size_t k = 0;
    for (std::size_t i = 0; i < fit.size(); ++i)
        if (fit[i].onset == SIZE_MAX || fit[i].start <= at) k = i;
    return fit[k];
}

void set_ranges(std::vector<Piece>& out, const std::vector<Match>& m) {
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i].m_lo = i == 0 ? 0 : first_match_at(m, out[i].start);
        out[i].m_hi = i + 1 < out.size() ? first_match_at(m, out[i + 1].start) : m.size();
        out[i].weight = 0.0;
        for (std::size_t k = out[i].m_lo; k < out[i].m_hi; ++k) out[i].weight += m[k].weight;
    }
}

}  // namespace

bool is_compressed_unit(const std::vector<Onset>& all) {
    return std::any_of(all.begin(), all.end(), [](const Onset& o) { return o.phrase >= 0; });
}

void guitar_pieces(const std::vector<Onset>& all, const std::vector<Onset>& on, const std::vector<Target>& targets,
                   const std::vector<Match>& m, const FitSettings& s, bool keep_feel, const std::vector<Piece>& fit,
                   std::vector<Piece>& out, GuitarRuling& g) {
    g = GuitarRuling{};
    g.compressed = true;
    out.clear();
    for (const Onset& o : all) g.beating_ignored += o.beating;
    std::vector<int> piece_phrase;   // per piece of `out`, until the merge
    std::vector<std::size_t> first;  // index in `on` of each phrase's first onset
    for (std::size_t i = 0; i < on.size(); ++i)
        if (i == 0 || on[i].phrase != on[i - 1].phrase) first.push_back(i);
    for (std::size_t f = 0; f < first.size(); ++f) {
        GuitarPhrase p;
        p.phrase = on[first[f]].phrase;
        p.start = on[first[f]].peak;
        for (const Onset& o : all) p.beating += o.beating && o.phrase == p.phrase;
        constant_of(on, targets, m, s, p);
        for (const Piece& x : fit)
            p.cut = p.cut || (x.onset != SIZE_MAX && x.onset != first[f] && on[x.onset].phrase == p.phrase);
        Piece head = f == 0 || fit.empty() ? (fit.empty() ? Piece{} : fit.front()) : covering(fit, p.start);
        head.onset = f == 0 ? SIZE_MAX : first[f];
        head.start = f == 0 ? 0.0 : p.start;
        if (p.known) p.shift = std::llround(s.strength * double(std::llround(std::clamp(-p.c, -s.max_lag, s.max_lag))));
        if (!p.cut) {
            // Rule 2: one constant shift, -c, scaled once as every piece is (6.4).
            const bool move = p.known && !keep_feel;
            head.want = move ? -p.c : 0.0;
            head.shift = move ? std::llround(s.strength * double(std::llround(std::clamp(-p.c, -s.max_lag, s.max_lag)))) : 0;
            if (!move) p.reason = keep_feel && p.known ? "already in time" : phrase_reason(on, p, s.rate);
        }
        out.push_back(head);
        piece_phrase.push_back(p.phrase);
        if (p.cut)
            for (const Piece& x : fit)
                if (x.onset != SIZE_MAX && x.onset != first[f] && on[x.onset].phrase == p.phrase)
                    out.push_back(x), piece_phrase.push_back(p.phrase);
        g.phrases.push_back(p);
    }
    // 00.4 rule 3 ends with 6.4's gate: a piece is corrected apart from its
    // phrase's constant (or from no move) only beyond max(tolerance,
    // 2 sigma), 6 ms for these heads. Without it the fit at Tight's 1.5 ms
    // cut a +14 ms riff with 4 ms of jitter into 15 pieces and moved parts
    // in time by 2 to 4 ms (G14a, G14d, measured 2026-12-01).
    set_ranges(out, m);
    for (std::size_t i = 0; i < out.size(); ++i) {
        // A phrase's first piece in a cut phrase came from the fit piece that
        // covered its start, which may hold the previous phrase's matches:
        // it takes its own matches' wanted shift instead.
        const bool head_of_cut_phrase = (i == 0 || piece_phrase[i] != piece_phrase[i - 1]) && i + 1 < out.size() &&
                                        piece_phrase[i + 1] == piece_phrase[i];
        if (head_of_cut_phrase && out[i].m_hi > out[i].m_lo) {
            std::vector<double> u, w;
            for (std::size_t k = out[i].m_lo; k < out[i].m_hi; ++k) u.push_back(m[k].want), w.push_back(m[k].weight);
            out[i].want = weighted_median(u, w);
            out[i].shift = std::llround(s.strength * double(std::llround(std::clamp(out[i].want, -s.max_lag, s.max_lag))));
        }
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        const GuitarPhrase* ph = nullptr;
        for (const GuitarPhrase& p : g.phrases)
            if (p.phrase == piece_phrase[i]) ph = &p;
        const bool constant = ph && ph->known && !keep_feel;
        const double base_want = constant ? -ph->c : 0.0;
        const std::int64_t base = constant ? ph->shift : 0;
        if (out[i].shift == base) continue;
        std::vector<double> sig;
        for (std::size_t k = out[i].m_lo; k < out[i].m_hi; ++k) sig.push_back(m[k].sigma);
        const double gate = std::max(effective_tolerance(s), sig.empty() ? 0.0 : 2.0 * median_of(sig));
        if (std::fabs(out[i].want - base_want) <= gate) out[i].shift = base, out[i].want = base_want;
    }
    // Equal neighbours are one piece: no join between them.
    std::vector<Piece> merged;
    for (const Piece& x : out)
        if (merged.empty() || merged.back().shift != x.shift) merged.push_back(x);
    out.swap(merged);
    set_ranges(out, m);
    for (const GuitarPhrase& p : g.phrases)
        if (!p.reason.empty() && (g.reason.empty() || reason_rank(p.reason) < reason_rank(g.reason))) g.reason = p.reason;
}

}  // namespace sonora::analyze::synctracks
