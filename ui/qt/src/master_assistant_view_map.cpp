// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_assistant_view_map.h"

#include <QStringList>
#include <QVariantList>

namespace sonora::ui {

using namespace ui_master;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString tone_name(Tone t) {
    switch (t) {
    case Tone::Within: return QStringLiteral("within");
    case Tone::Close: return QStringLiteral("close");
    case Tone::Beyond: return QStringLiteral("beyond");
    case Tone::None: break;
    }
    return QStringLiteral("none");
}

QVariantMap row_map(const RowView& r) {
    QVariantMap m;
    m["label"] = q(r.label);
    m["readout"] = q(r.readout);
    m["chip"] = q(r.chip);
    m["tone"] = tone_name(r.tone);
    m["note"] = q(r.note);
    return m;
}

QVariantList rows(const std::vector<RowView>& v) {
    QVariantList out;
    for (const auto& r : v) out << row_map(r);
    return out;
}

QVariantMap tile_map(const Tile& t) {
    QVariantMap m;
    m["value"] = q(t.value);
    m["caption"] = q(t.caption);
    m["chip"] = q(t.chip);
    m["tone"] = tone_name(t.tone);
    return m;
}

QVariantMap band_map(const BandBar& b) {
    QVariantMap m;
    m["hz"] = b.hz;
    m["valid"] = b.valid;
    m["deviation"] = b.deviation_db;
    m["hasBefore"] = b.has_before;
    m["before"] = b.before_db;
    m["tolerance"] = b.tolerance_db;
    m["tone"] = tone_name(b.tone);
    m["fixInMix"] = b.fix_in_mix;
    m["tip"] = q(b.tip);
    return m;
}

QVariantMap card_map(const CardView& c) {
    QVariantMap m;
    m["step"] = c.step;
    m["role"] = q(c.role);
    m["name"] = q(c.name);
    QStringList lines;
    for (const auto& l : c.lines) lines << q(l);
    m["lines"] = lines;
    m["edited"] = c.edited;
    m["pruned"] = c.pruned;
    m["prunedText"] = q(c.pruned_text);
    m["ghosted"] = c.ghosted;
    return m;
}

QVariantMap enabled_map(const Enabled& e) {
    QVariantMap m;
    m["chooseSource"] = e.choose_source;
    m["target"] = e.target;
    m["scope"] = e.scope;
    m["curve"] = e.curve;
    m["analyse"] = e.analyse;
    m["stop"] = e.stop;
    m["apply"] = e.apply;
    m["ab"] = e.ab;
    m["cancel"] = e.cancel;
    m["close"] = e.close;
    m["openMixBalance"] = e.open_mix_balance;
    m["openMasterStrip"] = e.open_master_strip;
    m["help"] = e.help;
    return m;
}

}  // namespace

QVariantMap master_assistant_view_map(const View& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["enabled"] = enabled_map(v.enabled);
    m["sourceName"] = q(v.source_name);
    m["destination"] = q(v.destination);
    m["lufs"] = v.lufs;
    m["ceiling"] = v.ceiling_dbtp;
    m["targetText"] = q(v.target_text);
    m["scopeRegion"] = v.scope_region;
    m["regionText"] = q(v.region_text);
    m["curveReference"] = v.curve_reference;
    m["lowEnd"] = q(v.low_end);
    m["curveText"] = q(v.curve_text);
    m["showProgress"] = v.show_progress;
    m["phase"] = v.phase;
    m["evaluation"] = v.evaluation;
    m["budget"] = v.budget;
    m["progressText"] = q(v.progress_text);
    m["progressFraction"] = v.progress_fraction;
    m["hasDiagnosis"] = v.has_diagnosis;
    QVariantList tiles;
    for (const auto& t : v.tiles) tiles << tile_map(t);
    m["tiles"] = tiles;
    QVariantList bands;
    for (const auto& b : v.bands) bands << band_map(b);
    m["bands"] = bands;
    m["worstBand"] = q(v.worst_band);
    m["stereo"] = rows(v.stereo);
    m["cost"] = rows(v.cost);
    m["dynamicLine"] = q(v.dynamic_line);
    m["measures"] = rows(v.measures);
    m["chainTitle"] = q(v.chain_title);
    QVariantList cards;
    for (const auto& c : v.cards) cards << card_map(c);
    m["cards"] = cards;
    m["showFix"] = v.show_fix;
    m["fixTitle"] = q(v.fix_title);
    m["fixReason"] = q(v.fix_reason);
    QStringList more;
    for (const auto& s : v.fix_more) more << q(s);
    m["fixMore"] = more;
    m["abAfter"] = v.ab_after;
    m["matchedBadge"] = v.matched_badge;
    m["gainText"] = q(v.gain_text);
    m["abNote"] = q(v.ab_note);
    m["mixBalanceTip"] = q(v.mix_balance_tip);
    m["appliedLabel"] = q(v.applied_label);
    return m;
}

}  // namespace sonora::ui
