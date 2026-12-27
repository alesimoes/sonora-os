// SPDX-License-Identifier: GPL-3.0-or-later
#include "mix_balance_view_map.h"

#include <QString>

#include "tone_match_view_map.h"

namespace sonora::ui {

using namespace ui_mix_balance;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString tone_key(Tone t) {
    switch (t) {
    case Tone::Within: return QStringLiteral("within");
    case Tone::Close: return QStringLiteral("close");
    case Tone::Beyond: return QStringLiteral("beyond");
    case Tone::None: break;
    }
    return QStringLiteral("none");
}

QVariantMap enabled_map(const Enabled& e) {
    QVariantMap m;
    m["analyse"] = e.analyse;
    m["stop"] = e.stop;
    m["scope"] = e.scope;
    m["target"] = e.target;
    m["chooseFile"] = e.choose_file;
    m["ab"] = e.ab;
    m["apply"] = e.apply;
    m["cancel"] = e.cancel;
    m["openInsertPanel"] = e.open_insert_panel;
    m["close"] = e.close;
    m["loudest"] = e.loudest;
    m["help"] = e.help;
    m["levels"] = e.levels;
    return m;
}

QVariantMap band_map(const BandRowView& b) {
    QVariantMap m;
    m["name"] = q(b.name);
    m["before"] = q(b.before);
    m["now"] = q(b.now);
    m["target"] = q(b.target);
    m["tol"] = q(b.tol);
    m["tone"] = tone_key(b.tone);
    m["word"] = q(b.word);
    m["chip"] = q(b.chip);
    m["note"] = q(b.note);
    m["beforePos"] = b.before_pos;
    m["nowPos"] = b.now_pos;
    m["hasTarget"] = b.has_target;
    return m;
}

QVariantMap metric_map(const MetricRowView& r) {
    QVariantMap m;
    m["name"] = q(r.name);
    m["readout"] = q(r.readout);
    m["limit"] = q(r.limit);
    m["tone"] = tone_key(r.tone);
    m["word"] = q(r.word);
    m["chip"] = q(r.chip);
    m["note"] = q(r.note);
    m["fill"] = r.fill;
    return m;
}

QVariantMap pair_map(const PairRowView& p) {
    QVariantMap m;
    m["names"] = q(p.names);
    m["band"] = q(p.band);
    m["contested"] = q(p.contested);
    m["tone"] = tone_key(p.tone);
    m["word"] = q(p.word);
    m["leaderKept"] = p.leader_kept;
    return m;
}

QVariantMap limit_map(const LimitChipView& l) {
    QVariantMap m;
    m["name"] = q(l.name);
    m["used"] = q(l.used);
    m["fraction"] = l.fraction;
    m["atLimit"] = l.at_limit;
    return m;
}

// The step as ChainStepCard reads a step: role, name, two readouts, dots.
QVariantMap step_map(const CardView& c, const StepView& s) {
    QVariantMap m;
    m["ghost"] = false;
    m["step"] = s.index;
    m["role"] = q(s.title);
    m["name"] = q(c.name);
    m["readout1"] = q(s.summary1);
    m["readout2"] = q(s.summary2);
    m["edited"] = s.edited;
    m["ncTag"] = false;
    m["ghostText"] = QString();
    m["reason"] = q(s.reason);
    m["sections"] = tone_match_sections(s.sections);
    return m;
}

QVariantMap card_map(const CardView& c) {
    QVariantMap m;
    m["key"] = q(c.key);
    m["label"] = q(c.label);
    m["name"] = q(c.name);
    m["stepsText"] = q(c.steps_text);
    m["notProposed"] = q(c.not_proposed);
    m["caution"] = c.caution;
    m["folded"] = c.folded;
    QVariantList steps;
    for (const auto& s : c.steps) steps << step_map(c, s);
    m["steps"] = steps;
    return m;
}

}  // namespace

QVariantMap mix_balance_view_map(const View& v) {
    QVariantMap m;
    m["state"] = q(state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["enabled"] = enabled_map(v.enabled);
    m["genre"] = q(v.genre);
    m["referenceMode"] = v.reference_mode;
    m["referenceName"] = q(v.reference_name);
    m["provisionalLine"] = v.provisional_line;
    m["provisionalText"] = q(v.provisional_text);
    m["resolvedNote"] = q(v.resolved_note);
    m["ncTag"] = v.nc_tag;
    QVariantList tracks;
    for (const auto& t : v.tracks) {
        QVariantMap r;
        r["id"] = q(t.id);
        r["name"] = q(t.name);
        r["role"] = q(t.role);
        r["selected"] = t.selected;
        r["leader"] = t.leader;
        tracks << r;
    }
    m["tracks"] = tracks;
    m["scopeCount"] = q(v.scope_count);
    m["roleNote"] = q(v.role_note);
    m["regionText"] = q(v.region_text);
    m["regionStart"] = v.region_start_s;
    m["regionEnd"] = v.region_end_s;
    m["showProgress"] = v.show_progress;
    m["progressText"] = q(v.progress_text);
    m["hasReport"] = v.has_report;
    QVariantList levels;
    for (const auto& l : v.levels) {
        QVariantMap r;
        r["id"] = q(l.id);
        r["name"] = q(l.name);
        r["from"] = q(l.from);
        r["to"] = q(l.to);
        r["change"] = q(l.change);
        r["reason"] = q(l.reason);
        r["accepted"] = l.accepted;
        levels << r;
    }
    m["levels"] = levels;
    QVariantList bands, metrics, pairs, limits, cards;
    for (const auto& b : v.bands) bands << band_map(b);
    for (const auto& r : v.metrics) metrics << metric_map(r);
    for (const auto& p : v.pairs) pairs << pair_map(p);
    for (const auto& l : v.limits) limits << limit_map(l);
    for (const auto& c : v.cards) cards << card_map(c);
    m["bands"] = bands;
    m["metrics"] = metrics;
    m["pairs"] = pairs;
    m["limits"] = limits;
    m["cards"] = cards;
    m["bandHead"] = q(v.band_head);
    m["pairsTitle"] = q(v.pairs_title);
    m["pairsMore"] = v.pairs_more;
    m["proposalTitle"] = q(v.proposal_title);
    m["foldedMore"] = v.folded_more;
    m["applyScope"] = q(scope_name(v.apply_scope));
    m["abWith"] = v.ab_with;
    m["gainText"] = q(v.gain_text);
    m["abNote"] = q(v.ab_note);
    return m;
}

QVariantMap mix_balance_values(const View& v) {
    QVariantMap out;
    for (const auto& c : v.cards)
        for (const auto& s : c.steps) {
            const QVariantMap one = tone_match_values(s.sections);
            for (auto it = one.begin(); it != one.end(); ++it) out.insert(it.key(), it.value());
        }
    return out;
}

}  // namespace sonora::ui
