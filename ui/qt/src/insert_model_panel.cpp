// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel's parameter panel (ADR-0057): which insert it shows, and what
// it shows of it, rebuilt when the document or the catalog changes: the
// title and subtitle, the controls and their sections, the meters and curves
// the plug-in declares, and its faceplate when it has one.
#include "insert_model.h"

#include <QLocale>
#include <algorithm>
#include <chrono>

#include "band_view.h"
#include "insert_model_detail.h"
#include "insert_panel_lists.h"
#include "insert_param_range.h"
#include "pdc_text.h"
#include "plugin_groups.h"
#include "session_model.h"

namespace sonora::ui {

using namespace model;

void InsertModel::openPanel(int track, int slot) {
    const SlotView v = ctl_.slot(track, slot);
    if (!v.present) return;
    if (panel_insert_ != v.insert) ctl_.compare_reset();
    panel_insert_ = v.insert;
    refreshPanel();
    emit compareChanged();
    emit panelChanged();
}

void InsertModel::closePanel() {
    if (panel_insert_ == kNoId) return;
    std::string why;
    if (ctl_.gesture_running()) report(ctl_.param_end(why), why);
    panel_insert_ = kNoId;
    panel_track_ = panel_slot_ = -1;
    // A/B belongs to the panel being open: the two sets are not kept
    // across a close, so they cannot outlive the session they were taken in.
    ctl_.compare_reset();
    refreshBands({});
    refreshTelemetry();
    refreshGraphs();
    refreshTrim(false);
    refreshPresets();
    emit compareChanged();
    emit panelChanged();
}

void InsertModel::locatePanel() {
    if (panel_insert_ == kNoId) return;
    if (!ctl_.locate(panel_insert_, panel_track_, panel_slot_)) {
        panel_insert_ = kNoId;
        panel_track_ = panel_slot_ = -1;
    }
}

void InsertModel::refreshPanel() {
    const bool was_open = panel_insert_ != kNoId;
    locatePanel();
    if (panel_insert_ == kNoId) {
        refreshFaceplate(nullptr);
        refreshBands({});
        refreshGraphs();
        refreshTrim(false);
        refreshPresets();
        if (was_open) emit panelChanged();
        return;
    }
    const SlotView v = ctl_.slot(panel_track_, panel_slot_);
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    panel_kind_ = p != nullptr ? q(p->id) : QString();
    refreshFaceplate(p);

    QString title = q(v.name);
    QString subtitle = QStringLiteral("%1 · Insert %2")
                           .arg(q(ctl_.strip_name(panel_track_)), q(slot_letter(panel_slot_)));
    if (p != nullptr) {
        subtitle += QStringLiteral(" · %1 %2 · %3")
                        .arg(QString::fromLatin1(format_name(p->format)), q(p->version), q(p->vendor));
        if (p->bridge != api::PluginBridge::None) subtitle += QStringLiteral(" · ") + runs_under(p->bridge);
    }
    if (v.latency_frames > 0) subtitle += QStringLiteral(" · latency %1 samples").arg(v.latency_frames);

    QVariantList params, sections, meters, curves;
    QVariantMap values;
    QString note;
    int past_cap = 0;
    if (p != nullptr) {
        const bool banded = band_layout_usable(*p);
        meters = panel_meter_list(*p, banded);
        curves = panel_curve_list(*p, banded);
    }
    if (p == nullptr) {
        note = q(v.name) + QStringLiteral(" is not in this engine's catalog, so its parameters are "
                                          "unknown here. Its saved values are kept as they are.");
    } else {
        for (const api::PluginParam& declared : p->params) {
            if ((declared.flags & api::kParamPastCap) != 0) {
                ++past_cap;
                continue;
            }
            const ParamInUse in_use = param_in_use(ctl_, panel_insert_, *p, declared);
            const api::PluginParam& each = in_use.param;
            const float value = in_use.value;
            const int step = param_step(each, value);
            // The plugin's own say (ADR-0057) over the generic rule, where
            // the parameter can take it: a switch needs two steps and a
            // choice at least two, which the catalog already guarantees.
            ParamControl control = param_control(each);
            QString control_text = control_name(control);
            switch (static_cast<api::PluginWidget>(each.widget)) {
                case api::PluginWidget::Knob: control_text = QStringLiteral("knob"); break;
                case api::PluginWidget::Fader: control_text = QStringLiteral("fader"); break;
                case api::PluginWidget::Switch: control_text = QStringLiteral("toggle"); break;
                case api::PluginWidget::Choice: control_text = QStringLiteral("choices"); break;
                case api::PluginWidget::Auto: break;
            }
            int steps = 0;
            QStringList labels;
            std::vector<std::string> label_text;
            if (step >= 0) {
                steps = static_cast<int>(each.steps >= 2 ? each.steps : 2);
                // A knob shows its step's text as its value; only a row
                // of choices draws every label.
                for (int i = 0; (control_text == QLatin1String("toggle") || control_text == QLatin1String("choices")) &&
                                i < steps;
                     ++i) {
                    label_text.push_back(param_text(*p, each, param_step_value(each, i)));
                    labels << q(label_text.back());
                }
            }
            QVariantMap m;
            m.insert(QStringLiteral("key"), q(each.key));
            m.insert(QStringLiteral("name"), q(each.name));
            m.insert(QStringLiteral("control"), control_text);
            m.insert(QStringLiteral("steps"), steps);
            m.insert(QStringLiteral("labels"), labels);
            // Every name of a choice, for a face that lists them where the
            // plain panel has a knob (more steps than a row holds).
            QStringList choices;
            for (const std::string& name : each.labels) choices << q(name);
            m.insert(QStringLiteral("choices"), choices);
            m.insert(QStringLiteral("choiceStyle"),
                     QString::fromLatin1(choice_style_name(choose_choice_style(label_text, steps))));
            m.insert(QStringLiteral("origin"), param_origin(each));
            m.insert(QStringLiteral("defaultPosition"), param_position(each, each.default_value));
            m.insert(QStringLiteral("section"), q(each.section));
            m.insert(QStringLiteral("unit"), q(each.unit));
            m.insert(QStringLiteral("defaultText"), q(param_text(*p, each, each.default_value)));
            m.insert(QStringLiteral("minText"), q(param_text(*p, each, each.min)));
            m.insert(QStringLiteral("maxText"), q(param_text(*p, each, each.max)));
            m.insert(QStringLiteral("curveSource"), q(each.curve_source));
            m.insert(QStringLiteral("automated"), ctl_.has_lane(panel_insert_, each.key));
            params << m;
            bool placed = false;
            for (QVariant& s : sections) {
                QVariantMap sm = s.toMap();
                if (sm.value(QStringLiteral("name")).toString() != m.value(QStringLiteral("section")).toString()) {
                    continue;
                }
                QVariantList in = sm.value(QStringLiteral("params")).toList();
                in << m;
                sm.insert(QStringLiteral("params"), in);
                s = sm;
                placed = true;
                break;
            }
            if (!placed) {
                QVariantMap sm;
                sm.insert(QStringLiteral("name"), m.value(QStringLiteral("section")));
                sm.insert(QStringLiteral("params"), QVariantList{m});
                sections << sm;
            }

            QVariantMap now;
            now.insert(QStringLiteral("text"), q(param_text(*p, each, value)));
            now.insert(QStringLiteral("position"), param_position(each, value));
            now.insert(QStringLiteral("step"), step);
            values.insert(q(each.key), now);
        }
        if (params.isEmpty() && past_cap == 0) note = QStringLiteral("This plugin has no parameters.");
        if (past_cap > 0) {
            note = QStringLiteral("%1 more parameters are past what one chain can automate; they "
                                  "are kept in the plugin's own state.")
                       .arg(past_cap);
        }
    }
    const QVariantMap info = slot_map(v, panel_slot_);
    if (p != nullptr) sections = live_sections(*p, sections, values);
    if (values != panel_values_) {
        panel_values_ = values;
        emit panelValuesChanged();
        // A drag in progress is not in the document yet.
        refreshStripUnits();
    }
    refreshBands(params);
    refreshTelemetry();
    refreshGraphs();
    refreshTrim(false);
    refreshPresets();
    if (title == panel_title_ && subtitle == panel_subtitle_ && params == panel_params_ &&
        note == panel_note_ && info == panel_slot_info_ && meters == panel_meters_ &&
        curves == panel_curves_ && sections == panel_sections_ && was_open) {
        return;
    }
    panel_title_ = title;
    panel_subtitle_ = subtitle;
    panel_params_ = params;
    panel_sections_ = sections;
    panel_meters_ = meters;
    panel_curves_ = curves;
    panel_note_ = note;
    panel_slot_info_ = info;
    emit panelChanged();
}

}  // namespace sonora::ui
