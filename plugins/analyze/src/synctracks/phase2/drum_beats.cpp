// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/drum_beats.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::synctracks::phase2 {

namespace {

bool is_backbone(const DrumHit& h) { return !h.ghost && !h.secondary; }

double reach_of(double period, double rate) { return std::min(0.050 * rate, 0.2 * period); }

void merge_role(std::vector<DrumHit>& role_hits, double rate, std::vector<DrumHit>& out) {
    std::sort(role_hits.begin(), role_hits.end(), [](const DrumHit& a, const DrumHit& b) { return a.t < b.t; });
    const double join = 0.008 * rate;
    std::vector<DrumHit> merged;
    for (const DrumHit& h : role_hits) {
        if (!merged.empty() && h.t - merged.back().t <= join) {
            merged.back().amp = std::max(merged.back().amp, h.amp);
            continue;  // the earliest member keeps its time and geometry
        }
        merged.push_back(h);
    }
    // Ghost notes against the local top (4.2c): the loudest of the role within +-2 s.
    const double span = 2.0 * rate;
    std::size_t lo = 0, hi = 0;
    for (std::size_t i = 0; i < merged.size(); ++i) {
        while (merged[lo].t < merged[i].t - span) ++lo;
        while (hi < merged.size() && merged[hi].t <= merged[i].t + span) ++hi;
        double top = 0.0;
        for (std::size_t j = lo; j < hi; ++j) top = std::max(top, merged[j].amp);
        merged[i].ghost = merged[i].amp < 0.25 * top;
    }
    out.insert(out.end(), merged.begin(), merged.end());
}

// Within the reach, hits more than a 32nd apart are different notes: a
// 32nd-note double kick (P/8, 70 ms at 107 bpm) puts its neighbours of the
// beat at 1.3 to 1.4 times the 50 ms reach, inside it as soon as the rough
// beat is 20 ms off, and the median of the beat's kick and its neighbour
// lands on the neighbour (owner's live session, 2026-12-02). Keep the note
// nearest the rough beat: its members, within P/16 of it, the flam and the
// mics of one stroke that the 8 ms merge left apart.
//
// Inside that note one drum gives one hit, its loudest: a drum plays one
// stroke on a beat, so a second onset of the same close mic within P/16 is
// its own ring retriggering the detector (validation D6: a snare's second
// onset 30 ms after its stroke was taken as evidence) or a flam's grace note,
// whose beat is the main stroke's.
void keep_nearest_note(const std::vector<DrumHit>& hits, std::vector<std::pair<double, double>>& vw,
                       std::vector<std::size_t>& used, double rough, double period) {
    if (vw.size() < 2) return;
    std::size_t near = 0;
    for (std::size_t i = 1; i < vw.size(); ++i)
        if (std::fabs(vw[i].first - rough) < std::fabs(vw[near].first - rough)) near = i;
    const double anchor = vw[near].first, half = period / 16.0;
    std::size_t out = 0;
    for (std::size_t i = 0; i < vw.size(); ++i) {
        if (std::fabs(vw[i].first - anchor) > half) continue;
        std::size_t same = out;
        for (std::size_t j = 0; j < out; ++j)
            if (hits[used[j]].role == hits[used[i]].role) same = j;
        if (same == out) vw[out] = vw[i], used[out] = used[i], ++out;
        else if (vw[i].second > vw[same].second) vw[same] = vw[i], used[same] = used[i];
    }
    vw.resize(out);
    used.resize(out);
}

}  // namespace

std::vector<DrumHit> backbone_hits(const std::vector<TrackRole>& roles, const std::vector<TrackHits>& tracks, double rate) {
    std::vector<DrumHit> by_role[6];
    for (std::size_t i = 0; i < roles.size() && i < tracks.size(); ++i) {
        if (!roles[i].in_kit) continue;
        const DrumRole r = roles[i].role;
        if (r == DrumRole::none || r == DrumRole::overhead) continue;  // overheads hear all: never a role's own hit
        const TrackHits& t = tracks[i];
        for (std::size_t j = 0; j < t.onsets.size(); ++j) {
            const DrumRole c = t.classes[j];
            // A close mic's own drum: a kick mic's snare bleed is not a kick.
            const bool own = r == DrumRole::kick ? c == DrumRole::kick
                             : r == DrumRole::snare ? (c == DrumRole::snare || c == DrumRole::hat || c == DrumRole::overhead)
                             : c != DrumRole::none;
            if (!own) continue;
            DrumHit h;
            h.t = t.onsets[j].peak;
            h.start = t.onsets[j].start;
            h.end = t.onsets[j].end;
            h.amp = t.profiles[j].amp;
            h.role = r;
            h.track = t.id;
            h.secondary = r == DrumRole::tom || r == DrumRole::hat;
            by_role[int(r)].push_back(h);
        }
    }
    std::vector<DrumHit> out;
    for (int r = 1; r < 6; ++r) merge_role(by_role[r], rate, out);
    std::sort(out.begin(), out.end(), [](const DrumHit& a, const DrumHit& b) { return a.t < b.t; });
    return out;
}

double pulse_period(const std::vector<DrumHit>& hits, double rate, double prior_bpm) {
    std::vector<double> t;
    for (const DrumHit& h : hits)
        if (is_backbone(h)) t.push_back(h.t);
    if (t.size() < 8) return 0.0;
    const double max_gap = 4.2 * rate;  // four beats at 60 bpm
    std::vector<double> gaps;
    for (std::size_t i = 0; i < t.size(); ++i)
        for (std::size_t j = i + 1; j < t.size() && t[j] - t[i] <= max_gap; ++j) gaps.push_back(t[j] - t[i]);
    std::sort(gaps.begin(), gaps.end());
    const double tol = 0.015 * rate;
    auto count_near = [&](double x) {
        const auto a = std::lower_bound(gaps.begin(), gaps.end(), x - tol), b = std::upper_bound(gaps.begin(), gaps.end(), x + tol);
        return double(b - a);
    };
    const double centre = prior_bpm > 0.0 ? prior_bpm : 115.0;
    auto score = [&](double bpm) {
        const double p = 60.0 * rate / bpm;
        double s = 0.0;
        for (int n = 1; n <= 4; ++n) s += count_near(n * p);
        const double o = std::log2(bpm / centre);
        return s * std::exp(-0.5 * o * o / (0.6 * 0.6));
    };
    double best = 0.0, best_bpm = 0.0;
    for (double bpm = 60.0; bpm <= 200.0; bpm += 0.25) {
        const double s = score(bpm);
        if (s > best) best = s, best_bpm = bpm;
    }
    if (best <= 0.0) return 0.0;
    double fine = best_bpm;
    for (double bpm = best_bpm - 0.5; bpm <= best_bpm + 0.5; bpm += 0.01) {
        const double s = score(bpm);
        if (s > best) best = s, fine = bpm;
    }
    return 60.0 * rate / fine;
}

double first_bar(const std::vector<DrumHit>& hits, double period, double rate) {
    std::vector<double> t;
    for (const DrumHit& h : hits)
        if (is_backbone(h)) t.push_back(h.t);
    // Wider than the tracker's reach: two neighbouring beats scattered
    // s = 15 ms apart in opposite directions are 50 ms from each other's
    // prediction one time in fifty (validation D1, seed 20: +23.7 ms then
    // -27.9 ms on beats 2 and 3), and a 50 ms reach then rejected beats 0 to
    // 2 and put bar 1 three beats late, 1637 ms. P/8 still keeps a
    // sixteenth (P/4) or an eighth pickup off the pulse.
    const double reach = std::max(reach_of(period, rate), period / 8.0);
    // The hit nearest x within r, or a negative time for none.
    auto hit_near = [&](double x, double r) {
        auto it = std::lower_bound(t.begin(), t.end(), x - r);
        double best = -1.0;
        for (; it != t.end() && *it <= x + r; ++it)
            if (best < 0.0 || std::fabs(*it - x) < std::fabs(best - x)) best = *it;
        return best;
    };
    // A later hit inside half a beat that sits nearer the followers' pulse
    // than c: c is a pickup before it, not the downbeat.
    auto nearer_after = [&](double c, double phase) {
        for (auto it = std::upper_bound(t.begin(), t.end(), c); it != t.end() && *it < c + 0.5 * period; ++it)
            if (std::fabs(*it - (c + phase)) < std::fabs(phase)) return true;
        return false;
    };
    // "Stays" steps from hit to hit, one period each. The period is the
    // song's: c + m P drifts from a drummer who speeds up later (validation
    // D2, +3 % from bar 9: P is 1.5 % short of the opening tempo, 33 ms by
    // m = 4, and with the scatter the first beat failed, so bar 1 fell a beat
    // late and the whole grid with it, 555 ms from the truth).
    // Each beat is predicted from the mean phase of the hits found so far,
    // not from the last one: stepping hit to hit carried one late beat into
    // the next prediction, so a single outlier broke every candidate before
    // it. One missed beat of beats 2 to 4 is allowed (a dropped or far-off
    // stroke); the beat right after c must be played, within P/5 (a beat 0
    // 45 ms late against a beat 1 27 ms early is 72 ms, past P/8: D1 s 15 ms
    // seed 88), or a loose stroke two beats before a rest would be bar 1, two
    // beats early. Then c itself must sit on the pulse its followers give,
    // and no later hit within half a beat may sit nearer it (a sixteenth
    // pickup at 200 bpm is 75 ms, inside the reach of a scattered beat 1).
    for (double c : t) {
        double phase_sum = 0.0;
        int found = 1, missed = 0;
        bool stays = true;
        for (int m = 1; m <= 4 && stays; ++m) {
            const double expect = c + m * period;
            const double next = hit_near(expect + phase_sum / found, m == 1 ? 0.2 * period : reach);
            if (next < 0.0) {
                stays = m > 1 && ++missed <= 1;
                continue;
            }
            phase_sum += next - expect;
            ++found;
        }
        if (!stays) continue;
        const double phase = phase_sum / (found - 1);  // where the followers put c's beat, re c
        if (std::fabs(phase) > reach || nearer_after(c, phase)) continue;
        return c;
    }
    return t.empty() ? -1.0 : t.front();
}

double weighted_median(std::vector<std::pair<double, double>> vw) {
    std::sort(vw.begin(), vw.end());
    double total = 0.0;
    for (const auto& p : vw) total += p.second;
    double acc = 0.0;
    for (const auto& p : vw) {
        acc += p.second;
        if (acc >= 0.5 * total) return p.first;
    }
    return vw.back().first;
}

std::vector<BeatEvidence> track_beats(std::vector<DrumHit>& hits, double bar1, double period, double rate,
                                      int beats_per_bar, double end_frame) {
    std::vector<BeatEvidence> beats;
    if (period <= 0.0 || hits.empty()) return beats;
    double last_t = 0.0;
    for (const DrumHit& h : hits) last_t = std::max(last_t, h.t);
    const double stop = std::min(end_frame, last_t + 2.0 * beats_per_bar * period);
    const double reach = reach_of(period, rate);
    std::vector<std::pair<int, double>> found;  // (k, y) with evidence, for the prediction
    int last_evidence = -1, since_backbone = 0;
    double rough = bar1;
    for (int k = 0; rough <= stop; ++k) {
        BeatEvidence b;
        b.k = k;
        b.rough = rough;
        // Toms and hats stand in only where the backbone is silent for over two bars (18.1).
        const bool allow_secondary = since_backbone > 2 * beats_per_bar;
        std::vector<std::pair<double, double>> vw;
        std::vector<std::size_t> used;
        const auto first = std::lower_bound(hits.begin(), hits.end(), rough - reach,
                                            [](const DrumHit& h, double x) { return h.t < x; });
        bool backbone = false;
        for (auto it = first; it != hits.end() && it->t <= rough + reach; ++it) {
            if (it->ghost || (it->secondary && !allow_secondary)) continue;
            const double w = std::max(1e-6, it->amp) * (it->secondary ? 0.25 : 1.0);
            vw.emplace_back(it->t, w);
            used.push_back(std::size_t(it - hits.begin()));
            backbone = backbone || !it->secondary;
        }
        keep_nearest_note(hits, vw, used, rough, period);
        for (const auto& p : vw) b.weight += p.second;
        if (!vw.empty()) {
            b.y = weighted_median(vw);
            b.sources = int(vw.size());
            for (auto i : used) hits[i].beat_used = k;
            found.emplace_back(k, b.y);
            last_evidence = k;
        }
        since_backbone = backbone ? 0 : since_backbone + 1;
        beats.push_back(b);
        // The rough pulse: a line through the last 8 beats with evidence,
        // its slope held within 15 % of the song's period. A line lags a
        // drummer whose tempo bends: one beat past n beats of y = c k^2 it
        // is off by about c (n^2 / 6 + n / 2) for n >> 1. The first rule took
        // 16 beats, 42 ms behind a drift of +-3 % over 16 bars at 108 bpm:
        // with the scatter the rough beat left the 50 ms reach and the
        // tracker lost the beat (live kit, 2026-12-02). 8 beats lag 12 ms
        // and predict within 0.78 times the beat scatter. (A parabola
        // through 16 beats has no lag on a steady bend, but it flings the
        // rough beat away across a break: validation D7 lost bar 17.)
        const std::size_t n = std::min<std::size_t>(8, found.size());
        if (n >= 4) {
            double sk = 0, sy = 0, skk = 0, sky = 0;
            for (std::size_t i = found.size() - n; i < found.size(); ++i) {
                sk += found[i].first, sy += found[i].second;
                skk += double(found[i].first) * found[i].first, sky += found[i].first * found[i].second;
            }
            const double den = n * skk - sk * sk;
            double slope = den > 0.0 ? (n * sky - sk * sy) / den : period;
            slope = std::max(0.85 * period, std::min(1.15 * period, slope));
            const double mk = sk / n, my = sy / n;
            rough = my + slope * (k + 1 - mk);
        } else {
            rough = (b.weight > 0.0 ? b.y : rough) + period;
        }
    }
    if (last_evidence < 0) return {};
    beats.resize(std::size_t(last_evidence) + 1);
    return beats;
}

double beat_scatter(const std::vector<BeatEvidence>& beats, double rate) {
    std::vector<double> d2;
    for (std::size_t k = 1; k + 1 < beats.size(); ++k)
        if (beats[k - 1].weight > 0 && beats[k].weight > 0 && beats[k + 1].weight > 0)
            d2.push_back(beats[k + 1].y - 2.0 * beats[k].y + beats[k - 1].y);
    const double floor = 0.001 * rate;
    if (d2.size() < 3) return floor;
    std::vector<double> s = d2;
    std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
    const double med = s[s.size() / 2];
    for (double& x : s) x = std::fabs(x - med);
    std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
    return std::max(floor, 1.4826 * s[s.size() / 2] / std::sqrt(6.0));
}

}  // namespace sonora::analyze::synctracks::phase2
