// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel: the panel's parameters under the hand. A value typed into its
// readout, a control dragged, stepped or returned to its default (one
// gesture, one undo step), and the A/B compare of the two sets.
#include "insert_model.h"

#include <algorithm>

#include "insert_param_range.h"
#include "insert_param_text.h"

namespace sonora::ui {

using namespace model;

namespace {
QString q(const std::string& s) { return QString::fromStdString(s); }
}  // namespace

bool InsertModel::dismissTopmost() {
    if (browserOpen()) {
        closeBrowser();
        return true;
    }
    if (!panelOpen()) return false;
    closePanel();
    return true;
}

bool InsertModel::paramSetText(const QString& key, const QString& text) {
    if (panel_insert_ == kNoId) return false;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return false;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        if (const int x = crossoverIndex(*p, each.key); x >= 0) {
            const QString refused = bandCrossoverType(x, text);
            if (!refused.isEmpty()) report(false, refused.toStdString());
            return refused.isEmpty();
        }
        const ParamTextResult r = parse_param_text(*p, param_in_use(ctl_, panel_insert_, *p, each).param, text.toStdString());
        std::string why = r.why;
        // Typing is a gesture of one, like a choice: the change, then its record.
        const bool ok = r.ok && ctl_.param_set(panel_insert_, each.key, r.value, why) &&
                        ctl_.param_end(why);
        report(ok, why);
        return ok;
    }
    return false;
}

QString InsertModel::compareSlot() const {
    return panel_insert_ == kNoId ? QStringLiteral("A") : QString(QChar::fromLatin1(ctl_.compare_slot(panel_insert_)));
}

void InsertModel::toggleCompare() {
    if (panel_insert_ == kNoId) return;
    std::string why;
    const bool ok = ctl_.compare_toggle(panel_insert_, why);
    report(ok, why);
    emit compareChanged();
}

void InsertModel::paramBegin() {
    if (panel_insert_ == kNoId) return;
    std::string why;
    if (!ctl_.param_begin(panel_insert_, why)) report(false, why);
}

void InsertModel::paramPosition(const QString& key, qreal position) {
    if (panel_insert_ == kNoId) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        // A crossover's knob stops against its neighbour, as its handle does.
        if (const int x = crossoverIndex(*p, each.key); x >= 0) {
            setCrossover(x, static_cast<double>(param_value_at(each, static_cast<float>(position))), false);
            return;
        }
        std::string why;
        const api::PluginParam in_use = param_in_use(ctl_, panel_insert_, *p, each).param;
        if (!ctl_.param_set(panel_insert_, each.key, param_value_at(in_use, static_cast<float>(position)),
                            why)) {
            report(false, why);
        }
        refreshPanel();
        return;
    }
}

void InsertModel::paramEnd() {
    std::string why;
    report(ctl_.param_end(why), why);
}

void InsertModel::paramStep(const QString& key, int step) {
    if (panel_insert_ == kNoId) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        std::string why;
        // A choice is a gesture of one: the change, then its record.
        const bool ok = ctl_.param_set(panel_insert_, each.key, param_step_value(each, step), why) &&
                        ctl_.param_end(why);
        report(ok, why);
        return;
    }
}

void InsertModel::paramReset(const QString& key) {
    if (panel_insert_ == kNoId) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        if (const int x = crossoverIndex(*p, each.key); x >= 0) {
            bandCrossoverReset(x);
            return;
        }
        std::string why;
        const bool ok = ctl_.param_set(panel_insert_, each.key, each.default_value, why) &&
                        ctl_.param_end(why);
        report(ok, why);
        return;
    }
}

}  // namespace sonora::ui
