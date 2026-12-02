// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/live_kit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

#include "synctracks/foreign.h"
#include "synctracks/phase2/drum_beats.h"
#include "synctracks/phase2/drum_windows.h"
#include "synctracks/sync_math.h"
#include "synctracks/tempo.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kLineReachMs = 60.0;

std::vector<std::string> tokens(const std::string& name) {
    std::vector<std::string> out(1);
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) out.back().push_back(char(std::tolower(u)));
        else if (!out.back().empty()) out.emplace_back();
    }
    if (out.back().empty()) out.pop_back();
    return out;
}

bool all_digits(const std::string& s, std::size_t from) {
    if (from >= s.size()) return false;
    for (std::size_t i = from; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

// A short key (the owner's CX, CH, T1) matches alone, with a number, or
// with a mic-position or effect suffix (CXVerb); a long one as a prefix.
bool token_is(const std::string& t, const char* key) {
    const std::string k(key);
    if (t.compare(0, k.size(), k) != 0) return false;
    if (t.size() == k.size() || k.size() >= 4) return true;
    if (all_digits(t, k.size())) return true;
    const std::string rest = t.substr(k.size());
    for (const char* s : {"verb", "room", "top", "bot", "up", "dn", "in", "out", "l", "r"})
        if (rest == s) return true;
    return false;
}

bool any_key(const std::string& t, std::initializer_list<const char*> keys) {
    for (const char* k : keys)
        if (token_is(t, k)) return true;
    return false;
}

bool tom_number(const std::string& t) { return t.size() >= 2 && t[0] == 't' && all_digits(t, 1); }

std::vector<double> strong_own_peaks(const std::vector<Onset>& on, double rate) {
    std::vector<double> t;
    for (const Onset& o : own_onsets(on, rate))
        if (o.strength >= kStrongOnset) t.push_back(o.peak);
    return t;
}

double nearest_gap(const std::vector<Target>& sorted, double x) {
    auto it = std::lower_bound(sorted.begin(), sorted.end(), x, [](const Target& t, double v) { return t.at < v; });
    double d = std::numeric_limits<double>::infinity();
    if (it != sorted.end()) d = std::min(d, std::fabs(it->at - x));
    if (it != sorted.begin()) d = std::min(d, std::fabs((it - 1)->at - x));
    return d;
}

// The beat line through the kit's heads: windows of constant tempo by the
// exact programme over bar lines, then the continuous fit (18.3).
void fit_line(const std::vector<Target>& heads, const std::vector<double>& beats, int bpb, double rate, DrumScan& s) {
    const std::vector<double> sb = smoothed_beats(beats);
    std::vector<phase2::BeatEvidence> ev(sb.size());
    std::vector<phase2::DrumHit> hits;
    const double reach = ms_to_frames(rate, kLineReachMs);
    for (std::size_t k = 0; k < sb.size(); ++k) {
        ev[k].k = int(k);
        ev[k].rough = ev[k].y = sb[k];
        const double gap = nearest_gap(heads, sb[k]);
        if (gap > reach) continue;
        auto it = std::lower_bound(heads.begin(), heads.end(), sb[k] - reach, [](const Target& t, double v) { return t.at < v; });
        for (; it != heads.end() && it->at <= sb[k] + reach; ++it)
            if (std::fabs(it->at - sb[k]) == gap) {
                ev[k].y = it->at;
                ev[k].weight = 1.0;
                ev[k].sources = 1;
                phase2::DrumHit h;
                h.t = it->at;
                h.amp = 1.0;
                hits.push_back(h);
                break;
            }
    }
    s.line = sb;
    if (sb.size() < std::size_t(2 * std::max(1, bpb))) return;
    const double scatter = phase2::beat_scatter(ev, rate);
    const phase2::WindowCut cut = phase2::cut_windows(ev, bpb, scatter);
    const phase2::DrumGrid grid = phase2::fit_grid(ev, cut, scatter);
    if (grid.empty()) return;
    s.line = grid.beat_times();
    for (const phase2::TempoWindow& w : phase2::describe_windows(grid, cut, ev, hits, rate, bpb))
        s.windows.push_back({w.bar_first, w.bar_last, w.bpm, w.confidence});
}

DrumPieceScan scan_piece(const std::vector<Onset>& on, const std::vector<double>& line, double rate) {
    DrumPieceScan p;
    std::vector<double> eighths;
    for (std::size_t k = 0; k < line.size(); ++k) {
        eighths.push_back(line[k]);
        if (k + 1 < line.size()) eighths.push_back(0.5 * (line[k] + line[k + 1]));
    }
    const double reach = ms_to_frames(rate, kLineReachMs);
    std::vector<double> d;
    for (double t : strong_own_peaks(on, rate)) {
        auto it = std::lower_bound(eighths.begin(), eighths.end(), t);
        double best = std::numeric_limits<double>::infinity();
        if (it != eighths.end()) best = t - *it;
        if (it != eighths.begin() && std::fabs(t - *(it - 1)) < std::fabs(best)) best = t - *(it - 1);
        if (std::fabs(best) <= reach) d.push_back(1000.0 * best / rate);
    }
    p.hits = d.size();
    if (d.empty()) return p;
    for (double x : d) {
        p.beyond5 += std::fabs(x) > 5.0;
        p.beyond15 += std::fabs(x) > 15.0;
        p.beyond30 += std::fabs(x) > 30.0;
    }
    p.median_ms = median_of(d);
    for (double& x : d) x = std::fabs(x - p.median_ms);
    p.mad_ms = 1.4826 * median_of(d);
    return p;
}

}  // namespace

const char* drum_piece_name(DrumPiece p) {
    switch (p) {
    case DrumPiece::kick: return "kick";
    case DrumPiece::snare: return "snare";
    case DrumPiece::tom: return "tom";
    case DrumPiece::hat: return "hat";
    case DrumPiece::overhead: return "overhead";
    case DrumPiece::room: return "room";
    case DrumPiece::other: break;
    }
    return "drum";
}

bool drum_piece_from_name(const std::string& name, DrumPiece& out) {
    for (const std::string& t : tokens(name)) {
        if (any_key(t, {"kick", "kik", "kck", "bumbo", "bmb", "bd"})) return out = DrumPiece::kick, true;
        if (any_key(t, {"snare", "caixa", "sn", "cx", "sd"})) return out = DrumPiece::snare, true;
        if (tom_number(t) || any_key(t, {"tom", "surdo", "floor", "ft"})) return out = DrumPiece::tom, true;
        if (any_key(t, {"hihat", "hat", "hh", "chimbal", "ch"})) return out = DrumPiece::hat, true;
        if (any_key(t, {"over", "ovh", "oh", "ohl", "ohr"})) return out = DrumPiece::overhead, true;
        if (any_key(t, {"room"})) return out = DrumPiece::room, true;
        if (any_key(t, {"drum", "bateria", "kit", "ride", "crash", "prato", "cym"})) return out = DrumPiece::other, true;
    }
    return false;
}

double kit_coincidence(const std::vector<Onset>& onsets, const std::vector<Target>& kit, double rate) {
    const std::vector<double> own = strong_own_peaks(onsets, rate);
    if (own.size() < 8 || kit.empty()) return 0.0;
    const double reach = ms_to_frames(rate, kKitCoincideMs);
    std::size_t hit = 0;
    for (double t : own) hit += nearest_gap(kit, t) <= reach;
    return double(hit) / double(own.size());
}

std::vector<std::size_t> live_kit_members(const std::vector<UnitFeatures>& f, const std::vector<std::string>& names,
                                          const std::vector<std::size_t>& backbone, const std::vector<Target>& kit_hits,
                                          double rate) {
    std::vector<std::size_t> out = backbone;
    for (std::size_t i = 0; i < f.size(); ++i) {
        if (std::find(backbone.begin(), backbone.end(), i) != backbone.end()) continue;
        DrumPiece p = DrumPiece::other;
        const bool hint = i < names.size() && drum_piece_from_name(names[i], p);
        const bool by_name = hint && f[i].perc >= kKitHintPerc;
        const bool by_sound = f[i].perc >= kKitMemberPerc && kit_coincidence(f[i].onsets, kit_hits, rate) >= kKitCoincide;
        if (by_name || by_sound) out.push_back(i);
    }
    std::sort(out.begin(), out.end());
    return out;
}

DrumScan drum_scan(const std::vector<UnitFeatures>& f, const std::vector<std::string>& names,
                   const std::vector<std::size_t>& kit, const std::vector<Target>& heads, const std::vector<double>& beats,
                   double bpm, int beats_per_bar, double rate) {
    DrumScan s;
    if (kit.empty() || beats.size() < 2 || !(rate > 0.0)) return s;
    s.ran = true;
    s.bpm = bpm;
    s.kit = kit;
    fit_line(heads, beats, beats_per_bar, rate, s);
    for (std::size_t i : kit) {
        if (i >= f.size()) continue;
        DrumPieceScan p = scan_piece(f[i].onsets, s.line, rate);
        p.unit = i;
        p.name = i < names.size() ? names[i] : std::to_string(i);
        if (!drum_piece_from_name(p.name, p.piece)) p.piece = DrumPiece::other;
        s.pieces.push_back(p);
    }
    return s;
}

std::vector<std::string> drum_scan_lines(const DrumScan& s) {
    std::vector<std::string> out;
    if (!s.ran) return out;
    char b[320];
    std::string t;
    std::snprintf(b, sizeof b, "drum scan: %.2f bpm, %zu window(s)", s.bpm, s.windows.size());
    t = b;
    for (const DrumScanWindow& w : s.windows) {
        std::snprintf(b, sizeof b, "; bars %d-%d %.1f bpm (conf %.2f)", w.bar_first, w.bar_last, w.bpm, w.confidence);
        t += b;
    }
    out.push_back(t);
    t = "drum scan: kit " + std::to_string(s.kit.size()) + " track(s):";
    for (const DrumPieceScan& p : s.pieces) t += " " + p.name + " (" + drum_piece_name(p.piece) + ")";
    out.push_back(t);
    for (const DrumPieceScan& p : s.pieces) {
        std::snprintf(b, sizeof b,
                      "drum scan: %-10s %-8s %4zu hits, median %+.1f ms, MAD %.1f ms, beyond 5/15/30 ms: %zu/%zu/%zu",
                      p.name.c_str(), drum_piece_name(p.piece), p.hits, p.median_ms, p.mad_ms, p.beyond5, p.beyond15,
                      p.beyond30);
        out.push_back(b);
    }
    return out;
}

std::string drum_scan_brief(const DrumScan& s) {
    if (!s.ran) return {};
    const DrumPieceScan* worst = nullptr;
    for (const DrumPieceScan& p : s.pieces)
        if (p.hits >= 8 && (!worst || p.mad_ms > worst->mad_ms)) worst = &p;
    char b[240];
    double lo = s.bpm, hi = s.bpm;
    for (const DrumScanWindow& w : s.windows) lo = std::min(lo, w.bpm), hi = std::max(hi, w.bpm);
    std::snprintf(b, sizeof b, "drum scan: %.1f bpm, %zu window(s) %.1f..%.1f, kit of %zu", s.bpm, s.windows.size(), lo, hi,
                  s.kit.size());
    std::string t = b;
    if (worst) {
        std::snprintf(b, sizeof b, "; loosest %s (%s): MAD %.1f ms, %zu beyond 15 ms", worst->name.c_str(),
                      drum_piece_name(worst->piece), worst->mad_ms, worst->beyond15);
        t += b;
    }
    return t;
}

}  // namespace sonora::analyze::synctracks
