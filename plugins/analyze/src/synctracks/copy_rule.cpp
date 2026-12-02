// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/copy_rule.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "synctracks/foreign.h"
#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kCopyPathMs = 12.0;

std::size_t count_in(const std::vector<double>& sorted, double lo, double hi) {
    return std::size_t(std::upper_bound(sorted.begin(), sorted.end(), hi) - std::lower_bound(sorted.begin(), sorted.end(), lo));
}

// Separate runs of spike members along the matches in time order.
std::size_t runs_of(const std::vector<Match>& m, const std::vector<bool>& in_spike) {
    std::vector<std::size_t> order(m.size());
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return m[a].at < m[b].at; });
    std::size_t runs = 0;
    bool prev = false;
    for (std::size_t k : order) {
        runs += in_spike[k] && !prev;
        prev = in_spike[k];
    }
    return runs;
}

void classify(const std::vector<Match>& m, const std::vector<Onset>& own, Spike& sp) {
    std::vector<bool> in_spike(m.size(), false);
    for (std::size_t k : sp.members) in_spike[k] = true;
    std::vector<double> a_spike, a_rest;
    for (std::size_t k = 0; k < m.size(); ++k)
        (in_spike[k] ? a_spike : a_rest).push_back(m[k].onset < own.size() ? double(own[m[k].onset].amp) : 0.0);
    sp.quieter = !a_spike.empty() && !a_rest.empty() && median_of(a_spike) <= 0.5 * median_of(a_rest);
    sp.runs = runs_of(m, in_spike);
    sp.nearly_all = double(sp.n_c) >= 0.8 * double(m.size());
}

Matched match_onsets(std::vector<Onset> all, const std::vector<Target>& targets, const BeatGrid& grid, const CopySettings& s) {
    Matched x;
    x.all = std::move(all);
    x.own = own_onsets(x.all, s.rate);
    x.lag = coarse_lag(x.own, targets, s.rate, s.max_lag);
    if (!x.lag.beyond) x.m = match_unit(x.own, targets, x.lag, grid, MatchSettings{s.max_lag, s.rate});
    return x;
}

// Marks foreign every onset of `all` that a spike member was matched from.
void mark_spike(const Matched& x, const Spike& sp, std::vector<Onset>& all) {
    for (std::size_t k : sp.members) {
        const double at = x.own[x.m[k].onset].peak;
        for (Onset& o : all)
            if (o.peak == at) o.foreign = true;
    }
}

// The second pick (4.2c): the detection function at 0 within +-6 ms of each
// spike onset, picked again; its onsets are the unit's when they give at
// least 6 matches that pass the rhythm test (6.3) and sit elsewhere than
// the spike (median more than 3 ms from d_c) or scatter (spread over 3 ms).
bool second_pick(const Members& audio, const std::vector<Target>& targets, const BeatGrid& grid, const CopySettings& s,
                 const Matched& x, Spike& sp, Matched& out) {
    std::vector<double> mask;
    for (std::size_t k : sp.members) mask.push_back(x.own[x.m[k].onset].peak);
    std::sort(mask.begin(), mask.end());
    std::vector<Onset> re;
    detect_onsets(audio, s.rate, nullptr, re, mask, ms_to_frames(s.rate, 6.0));
    if (s.foreign_window > 0.0) mark_foreign(re, s.foreign_window);
    sp.second_pick = true;
    out = match_onsets(std::move(re), targets, grid, s);
    for (const Match& m : out.m) sp.second_deltas.push_back(m.delta);
    if (out.m.size() < 6) return false;
    const double from = out.m.front().at - s.max_lag, to = out.m.back().at + s.max_lag;
    UnitStats st = unit_stats(out.m, matchable_count(out.own, s.rate), strong_targets_in(targets, from, to), false);
    rhythm_test(out.m, out.lag.lag, st);
    if (!follows_reference(st)) return false;
    // 4.2c does not attempt bleed louder than the unit's own notes: a
    // population quieter than the spike is not the unit hidden behind it
    // (deviation, ADR-0353 amendments: the click and burst controls, no
    // scatter, gave the second pick a quiet population at a fixed delay).
    std::vector<double> a_new, a_spike;
    for (const Match& m : out.m) a_new.push_back(double(out.own[m.onset].amp));
    for (std::size_t k : sp.members) a_spike.push_back(double(x.own[x.m[k].onset].amp));
    sp.second_amp = median_of(a_new) / std::max(1e-12, median_of(a_spike));
    if (sp.second_amp < 1.0) return false;
    const double three = ms_to_frames(s.rate, 3.0);
    return std::fabs(median_of(sp.second_deltas) - sp.d_c) > three || st.spread > three;
}

}  // namespace

Spike find_spike(const std::vector<Match>& m, const std::vector<Onset>& own, double rate, double max_lag) {
    Spike sp;
    if (m.empty()) return sp;
    std::vector<double> d;
    for (const Match& x : m) d.push_back(x.delta);
    std::sort(d.begin(), d.end());
    sp.deltas = d;
    const double half = ms_to_frames(rate, 0.5), step = ms_to_frames(rate, 0.25);
    // Over the acoustic path only (deviation, ADR-0353 amendments): a copy
    // of the reference sits within the mics' distance, under 12 ms (4.2c).
    // Searched over +-max_lag, S21's own bass line, offset +20 ms with no
    // scatter, was the larger spike, and the second pick then masked every
    // bass note and kept the bleed.
    const int steps = int(std::floor(std::min(max_lag, ms_to_frames(rate, kCopyPathMs)) / step));
    for (int k = -steps; k <= steps; ++k) {
        const double c = double(k) * step;
        const std::size_t n = count_in(d, c - half, c + half);
        if (n > sp.n_c) sp.n_c = n, sp.d_c = c;
    }
    const double outer = ms_to_frames(rate, 10.5);
    const std::size_t near = count_in(d, sp.d_c - outer, sp.d_c + outer);
    sp.rate = double(near - sp.n_c) / 20.0;
    sp.found = sp.n_c >= 5 && double(sp.n_c) >= 4.0 * std::max(sp.rate, 0.25);
    if (!sp.found) return sp;
    for (std::size_t k = 0; k < m.size(); ++k)
        if (std::fabs(m[k].delta - sp.d_c) <= half) sp.members.push_back(k);
    classify(m, own, sp);
    return sp;
}

Spike resolve_copies(const Members& audio, const std::vector<Target>& targets, const BeatGrid& grid,
                     const CopySettings& s, Matched& x) {
    Spike sp = find_spike(x.m, x.own, s.rate, s.max_lag);
    if (!sp.found) return sp;
    if (!sp.nearly_all) {
        // A nudged region or a synthetic stretch has a spike too (S3); bleed
        // is quieter than the notes or falls between them all along.
        if (!sp.quieter && 2 * sp.runs < sp.n_c) return sp;
        std::vector<Onset> all = x.all;
        mark_spike(x, sp, all);
        x = match_onsets(std::move(all), targets, grid, s);
        sp.foreign = true;
        return sp;
    }
    Matched re;
    if (!second_pick(audio, targets, grid, s, x, sp, re)) return sp;  // a locked part: used as it is
    // The spike's onsets stay in the record, marked, for the count.
    for (std::size_t k : sp.members) {
        Onset o = x.own[x.m[k].onset];
        o.foreign = true;
        re.all.push_back(o);
    }
    std::stable_sort(re.all.begin(), re.all.end(), [](const Onset& a, const Onset& b) { return a.peak < b.peak; });
    x = std::move(re);
    sp.foreign = true;
    return sp;
}

}  // namespace sonora::analyze::synctracks
