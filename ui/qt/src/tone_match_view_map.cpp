// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_view_map.h"

#include <QString>
#include <QStringList>

#include "sonora/ui_tone_match/tone_match_chain.h"

namespace sonora::ui {

using namespace ui_tone_match;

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
    m["chooseFile"] = e.choose_file;
    m["handles"] = e.handles;
    m["suggest"] = e.suggest;
    m["useRegion"] = e.use_region;
    m["classSelect"] = e.class_select;
    m["isolation"] = e.isolation;
    m["backend"] = e.backend;
    m["recordDi"] = e.record_di;
    m["chooseDi"] = e.choose_di;
    m["match"] = e.match;
    m["stop"] = e.stop;
    m["ab"] = e.ab;
    m["apply"] = e.apply;
    m["cancel"] = e.cancel;
    m["openInsertPanel"] = e.open_insert_panel;
    m["close"] = e.close;
    m["help"] = e.help;
    return m;
}

QVariantMap meter_map(const MeterView& m) {
    QVariantMap o;
    o["name"] = q(m.name);
    o["tone"] = tone_key(m.tone);
    o["word"] = q(m.word);
    o["readout"] = q(m.readout);
    o["fill"] = m.fill;
    o["note"] = q(m.note);
    o["bestSoFar"] = m.best_so_far;
    o["greyed"] = m.greyed;
    QVariantList rows;
    for (const auto& r : m.rows) {
        QVariantMap row;
        row["label"] = q(r.label);
        row["readout"] = q(r.readout);
        row["tolerance"] = q(r.tolerance);
        row["tone"] = tone_key(r.tone);
        rows << row;
    }
    o["rows"] = rows;
    return o;
}

QVariantMap card_map(const CardView& c) {
    QVariantMap o;
    o["step"] = c.step;
    o["role"] = q(c.role);
    o["name"] = q(c.name);
    o["readout1"] = q(c.readout1);
    o["readout2"] = q(c.readout2);
    o["edited"] = c.edited;
    o["ncTag"] = c.nc_tag;
    o["ghost"] = c.ghost;
    o["ghostText"] = q(c.ghost_text);
    return o;
}

}  // namespace

QVariantMap tone_match_view_map(const View& v) {
    QVariantMap m;
    m["state"] = QString::fromLatin1(state_name(v.state));
    m["status"] = q(v.status);
    m["held"] = v.held;
    m["enabled"] = enabled_map(v.enabled);
    m["referenceName"] = q(v.reference_name);
    m["lengthS"] = v.length_s;
    m["regionConfirmed"] = v.region_confirmed;
    m["regionSuggested"] = v.region_suggested;
    m["regionStart"] = v.region_start_s;
    m["regionEnd"] = v.region_end_s;
    m["regionText"] = q(v.region_text);
    m["diText"] = q(v.di_text);
    m["backendText"] = q(v.backend_text);
    m["isolationOn"] = v.isolation_on;
    m["backendMl"] = v.backend_ml;
    m["mlAvailable"] = v.ml_available;
    m["backendMarked"] = v.backend_marked;
    m["showProgress"] = v.show_progress;
    m["evaluation"] = v.evaluation;
    m["budget"] = v.budget;
    m["progressText"] = q(v.progress_text);
    QVariantList meters;
    for (const auto& x : v.meters) meters << meter_map(x);
    m["meters"] = meters;
    m["withinCount"] = v.within_count;
    m["chainTitle"] = q(v.chain_title);
    QVariantList cards;
    for (const auto& c : v.cards) cards << card_map(c);
    m["cards"] = cards;
    m["anyNcTag"] = v.any_nc_tag;
    m["abMine"] = v.ab_mine;
    m["gainText"] = q(v.gain_text);
    m["abNote"] = q(v.ab_note);
    return m;
}

QVariantMap tone_match_meter_map(const MeterView& m) { return meter_map(m); }
QVariantMap tone_match_card_map(const CardView& c) { return card_map(c); }

QVariantList tone_match_sections(const std::vector<CellSection>& sections) {
    QVariantList out;
    for (const auto& s : sections) {
        QVariantList params;
        for (const auto& p : s.params) {
            QVariantMap c;
            c["key"] = q(p.key);
            c["name"] = q(p.name);
            c["control"] = p.choices > 1 ? QStringLiteral("choices") : QStringLiteral("knob");
            // The lit arc starts at the zero of a range that spans it.
            c["origin"] = (p.min < 0.0 && p.max > 0.0) ? param_position(p, 0.0) : 0.0;
            c["defaultPosition"] = param_position(p, p.default_value);
            c["automated"] = false;
            c["choiceStyle"] = p.choices <= 6 ? QStringLiteral("segments") : QStringLiteral("dropdown");
            QStringList labels;
            for (const auto& l : p.labels) labels << q(l);
            c["labels"] = labels;
            params << c;
        }
        QVariantMap sec;
        sec["name"] = q(s.name);
        sec["params"] = params;
        out << sec;
    }
    return out;
}

QVariantMap tone_match_values(const std::vector<CellSection>& sections) {
    QVariantMap out;
    for (const auto& s : sections)
        for (const auto& p : s.params) {
            QVariantMap v;
            v["text"] = q(format_param(p, p.value));
            v["position"] = param_position(p, p.value);
            v["step"] = p.choices > 1 ? static_cast<int>(p.value - p.min + 0.5) : -1;
            out[q(p.key)] = v;
        }
    return out;
}

}  // namespace sonora::ui
