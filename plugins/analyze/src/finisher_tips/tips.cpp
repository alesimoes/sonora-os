// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/finisher_tips.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"

namespace sonora::analyze::finisher_tips {

double band_mean(const BandArray& curve, double lo_hz, double hi_hz) {
    const BandArray centres = tonaltrim::band_centres();
    double sum = 0.0;
    int n = 0;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        if (centres[b] < lo_hz || centres[b] > hi_hz || !std::isfinite(curve[b])) continue;
        sum += curve[b];
        ++n;
    }
    return n > 0 ? sum / n : 0.0;
}

namespace {

double metric_of(const TipRule& r, const Snapshot& s) {
    switch (r.metric) {
        case Metric::BandExcess: return band_mean(s.excess_db, r.lo_hz, r.hi_hz);
        case Metric::Open: return s.open_db;
        case Metric::Width: return s.width_db;
        case Metric::Balance: return s.balance_db;
        case Metric::Reduction: return s.reduction_db;
        case Metric::Saturation: return s.sat_percent;
    }
    return 0.0;
}

// How far past the threshold the metric is; <= 0: the rule does not fire.
double past_threshold(const TipRule& r, double v) {
    if (!std::isfinite(v)) return 0.0;
    switch (r.op) {
        case Op::Above: return v - r.threshold;
        case Op::Below: return r.threshold - v;
        case Op::AbsAbove: return std::fabs(v) - std::fabs(r.threshold);
    }
    return 0.0;
}

double severity(const TipRule& r, double past, const TipRules& rules) {
    return r.weight * (1.0 + past / rules.severity_scale[static_cast<std::size_t>(r.metric)]);
}

bool applies(const TipRule& r, const Snapshot& s) {
    const bool needs_stereo = r.metric == Metric::Width || r.metric == Metric::Balance;
    return !(needs_stereo && !s.stereo);
}

bool names(const std::vector<std::string>& list, const std::string& id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}

// "2", "2.5"; with a decimal comma in Portuguese.
std::string number(double v, int decimals, Lang lang) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
    std::string s = buf;
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    if (lang == Lang::Pt) std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

void replace_all(std::string& s, const std::string& key, const std::string& with) {
    for (std::size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + with.size()))
        s.replace(at, key.size(), with);
}

std::string render(const TipText& t, Lang lang, const std::string& who, const Tip& tip) {
    std::string s = lang == Lang::Pt ? t.pt : t.en;
    replace_all(s, "{who}", who);
    replace_all(s, "{lo}", number(tip.lo_hz, 0, lang));
    replace_all(s, "{hi}", number(tip.hi_hz, 0, lang));
    replace_all(s, "{lo_khz}", number(tip.lo_hz / 1000.0, 1, lang));
    replace_all(s, "{hi_khz}", number(tip.hi_hz / 1000.0, 1, lang));
    replace_all(s, "{amount}", number(tip.amount_db, 1, lang));
    replace_all(s, "{value}", number(std::fabs(tip.value), 1, lang));
    return s;
}

double suggested_amount(const TipRule& r, double v, const TipRules& rules) {
    double raw = 0.0;
    switch (r.metric) {
        case Metric::BandExcess:
        case Metric::Open:
        case Metric::Balance: raw = std::fabs(v) * r.fraction; break;
        // Width, peaks and "at its limit" are told in words: there is no
        // one fader to move by a number of dB.
        case Metric::Width:
        case Metric::Reduction:
        case Metric::Saturation: return 0.0;
    }
    return std::clamp(std::round(raw * 2.0) / 2.0, 0.5, rules.max_amount_db);
}

// The track whose own excess in the rule's band best explains the master's:
// same sign, at least blame_min_db, a suspect profile before any other.
const Snapshot* blame(const TipRule& r, double master_value, const std::vector<Snapshot>& tracks,
                      const TipRules& rules) {
    const Snapshot* best = nullptr;
    double best_score = 0.0;
    for (const Snapshot& t : tracks) {
        const double tv = band_mean(t.excess_db, r.lo_hz, r.hi_hz);
        if (!(tv * master_value > 0.0)) continue;
        const bool suspect = names(r.profiles, t.profile);
        // A track the rule does not expect must make a stronger case.
        if (std::fabs(tv) < (suspect ? 1.0 : 2.0) * rules.blame_min_db) continue;
        const double score = std::fabs(tv) * (suspect ? 2.0 : 1.0);
        if (best == nullptr || score > best_score) {
            best = &t;
            best_score = score;
        }
    }
    return best;
}

bool overlaps(const Tip& a, const Tip& b) { return a.lo_hz < b.hi_hz && b.lo_hz < a.hi_hz; }

bool already_said(const std::vector<Tip>& tips, const Tip& t) {
    for (const Tip& o : tips)
        if (o.target == t.target && overlaps(o, t) && (o.value > 0.0) == (t.value > 0.0)) return true;
    return false;
}

void add_master_tips(const Snapshot& master, const std::vector<Snapshot>& tracks, const TipRules& rules,
                     Lang lang, std::vector<Tip>& out) {
    for (const TipRule& r : rules.rules) {
        if (r.scope != Scope::Master || !applies(r, master)) continue;
        const double v = metric_of(r, master);
        const double past = past_threshold(r, v);
        if (!(past > 0.0)) continue;
        Tip t;
        t.rule = r.id;
        t.value = v;
        t.severity = severity(r, past, rules);
        t.lo_hz = r.lo_hz;
        t.hi_hz = r.hi_hz;
        t.amount_db = suggested_amount(r, v, rules);
        const Snapshot* who = r.metric == Metric::BandExcess ? blame(r, v, tracks, rules) : nullptr;
        if (who != nullptr) {
            t.target = who->name.empty() ? who->profile : who->name;
            t.text = render(r.text, lang, t.target, t);
        } else {
            const bool has_master_text = !r.text_master.en.empty();
            t.text = render(has_master_text ? r.text_master : r.text, lang, "", t);
        }
        out.push_back(std::move(t));
    }
}

void add_track_tips(const std::vector<Snapshot>& tracks, const TipRules& rules, Lang lang, std::vector<Tip>& out) {
    for (const Snapshot& s : tracks) {
        for (const TipRule& r : rules.rules) {
            if (r.scope != Scope::Track || !applies(r, s)) continue;
            if (!r.profiles.empty() && !names(r.profiles, s.profile)) continue;
            const double v = metric_of(r, s);
            const double past = past_threshold(r, v);
            if (!(past > 0.0)) continue;
            Tip t;
            t.rule = r.id;
            t.target = s.name.empty() ? s.profile : s.name;
            t.value = v;
            t.severity = severity(r, past, rules);
            t.lo_hz = r.lo_hz;
            t.hi_hz = r.hi_hz;
            t.amount_db = suggested_amount(r, v, rules);
            // The master rule that named this track for this band already
            // says it, with the mix as its reason.
            if (r.metric == Metric::BandExcess && already_said(out, t)) continue;
            t.text = render(r.text, lang, t.target, t);
            out.push_back(std::move(t));
        }
    }
}

std::vector<Tip> ranked(std::vector<Tip> tips, const TipRules& rules) {
    std::stable_sort(tips.begin(), tips.end(), [](const Tip& a, const Tip& b) { return a.severity > b.severity; });
    if (tips.size() > rules.max_tips) tips.resize(rules.max_tips);
    return tips;
}

}  // namespace

std::string profile_id(bool master, int index) {
    const auto& set = finisher::factory_profiles(master ? finisher::Variant::Master : finisher::Variant::Track);
    return index >= 0 && static_cast<std::size_t>(index) < set.size() ? set[static_cast<std::size_t>(index)].id
                                                                       : std::string();
}

bool make_snapshot(const SnapshotInput& in, Snapshot& out) {
    if (in.applied == nullptr || in.excess == nullptr) return false;
    const auto finite = [](double v) { return std::isfinite(v) ? v : 0.0; };
    Snapshot s;
    s.name = in.master ? std::string() : in.name;
    s.profile = profile_id(in.master, in.profile_index);
    s.master = in.master;
    s.stereo = in.stereo;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        s.applied_db[b] = finite(in.applied[b]);
        s.excess_db[b] = finite(in.excess[b]);
    }
    s.balance_db = finite(in.balance_db);
    s.width_db = finite(in.width_db);
    s.open_db = finite(in.open_db);
    s.reduction_db = finite(in.reduction_db);
    s.sat_percent = finite(in.sat_percent);
    out = std::move(s);
    return true;
}

std::vector<Tip> make_tips(const Snapshot& master, const std::vector<Snapshot>& tracks, const TipRules& rules,
                           Lang lang) {
    std::vector<Tip> tips;
    add_master_tips(master, tracks, rules, lang, tips);
    add_track_tips(tracks, rules, lang, tips);
    return ranked(std::move(tips), rules);
}

std::vector<Tip> make_track_tips(const std::vector<Snapshot>& tracks, const TipRules& rules, Lang lang) {
    std::vector<Tip> tips;
    add_track_tips(tracks, rules, lang, tips);
    return ranked(std::move(tips), rules);
}

}  // namespace sonora::analyze::finisher_tips
