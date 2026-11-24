// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel: a parameter value typed into its readout.
#include "insert_model.h"
#include "insert_param_text.h"

namespace sonora::ui {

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
        const ParamTextResult r = parse_param_text(*p, each, text.toStdString());
        std::string why = r.why;
        // Typing is a gesture of one, like a choice: the change, then its record.
        const bool ok = r.ok && ctl_.param_set(panel_insert_, each.key, r.value, why) &&
                        ctl_.param_end(why);
        report(ok, why);
        return ok;
    }
    return false;
}

}  // namespace sonora::ui
