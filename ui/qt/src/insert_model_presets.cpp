// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel: the panel's presets (ADR-0393). The library is read when the
// panel turns to another plug-in, when the menu opens, and after a save or a
// delete; which preset the insert stands at is worked out from its values on
// every change, so an undo, a drag or another interface's edit is told right.
#include "insert_model.h"
#include "insert_model_detail.h"
#include "session_model.h"

namespace sonora::ui {

void InsertModel::setPresetLibrary(presets::ParamPresetLibrary* library) {
    preset_library_ = library;
    reloadPresets();
}

void InsertModel::readPresets(const api::PluginInfo* plugin) {
    preset_native_ = plugin != nullptr && preset_library_ != nullptr ? preset_native(*plugin) : std::string();
    preset_kind_ = plugin != nullptr ? plugin->id : std::string();
    preset_list_ = {};
    preset_rows_.clear();
    if (preset_native_.empty()) return;
    preset_list_ = preset_library_->list(preset_native_);
    preset_rows_ = preset_rows(*plugin, preset_list_);
}

void InsertModel::reloadPresets() {
    readPresets(panel_insert_ != kNoId ? ctl_.plugin_of(panel_insert_) : nullptr);
    refreshPresets();
}

void InsertModel::refreshPresets() {
    const api::PluginInfo* plugin = panel_insert_ != kNoId ? ctl_.plugin_of(panel_insert_) : nullptr;
    if ((plugin != nullptr ? plugin->id : std::string()) != preset_kind_) readPresets(plugin);

    QVariantMap out;
    out.insert(QStringLiteral("available"), !preset_native_.empty());
    if (!preset_native_.empty()) {
        const auto last = preset_last_.find(panel_insert_);
        const std::string last_id = last == preset_last_.end() ? std::string() : last->second;
        const PresetRow* at = matching_row(preset_rows_, ctl_.values_of(panel_insert_), last_id);
        const PresetRow* from = at != nullptr ? at : find_row(preset_rows_, last_id);
        out.insert(QStringLiteral("currentId"), at != nullptr ? q(at->id) : QString());
        out.insert(QStringLiteral("label"), from == nullptr ? QStringLiteral("Presets")
                                            : at != nullptr ? q(from->name)
                                                            : q(from->name) + QStringLiteral(" (edited)"));
        // The user's preset the insert stands at or came from: what Delete
        // deletes and Save offers to replace.
        const bool user = from != nullptr && from->user;
        out.insert(QStringLiteral("userId"), user ? q(from->id) : QString());
        out.insert(QStringLiteral("userName"), user ? q(from->name) : QString());
        out.insert(QStringLiteral("entries"), presetEntries(at));
    }
    if (out != panel_presets_) {
        panel_presets_ = out;
        emit presetsChanged();
    }
    if (preset_insert_ == panel_insert_) return;
    preset_insert_ = panel_insert_;
    emit panelInsertChanged();
}

// MenuList's rows: a heading before each group, a mark on the one that plays.
QVariantList InsertModel::presetEntries(const PresetRow* at) const {
    QVariantList out;
    std::string group;
    for (const PresetRow& r : preset_rows_) {
        if (r.group != group) {
            group = r.group;
            out.append(QVariantMap{{QStringLiteral("header"), q(group)}});
        }
        QVariantMap row;
        row.insert(QStringLiteral("name"), QStringLiteral("preset_") + q(r.id));
        row.insert(QStringLiteral("presetId"), q(r.id));
        row.insert(QStringLiteral("label"), at == &r ? q(r.name) + QStringLiteral("  \u2713") : q(r.name));
        out.append(row);
    }
    int i = 0;
    for (const std::string& problem : preset_list_.problems)
        out.append(QVariantMap{{QStringLiteral("note"), true},
                               {QStringLiteral("name"), QStringLiteral("presetProblem_%1").arg(i++)},
                               {QStringLiteral("label"), QStringLiteral("Could not be read: ") + q(problem)}});
    return out;
}

void InsertModel::loadPreset(const QString& id) {
    const PresetRow* row = find_row(preset_rows_, id.toStdString());
    if (row == nullptr || panel_insert_ == kNoId) return;
    std::string why;
    const std::string row_id = row->id;
    const bool ok = ctl_.load_values(panel_insert_, row->name, row->values, why);
    if (ok) preset_last_[panel_insert_] = row_id;
    report(ok, why);
}

QVariantMap InsertModel::savePreset(const QString& name, bool replace) {
    const api::PluginInfo* plugin = panel_insert_ != kNoId ? ctl_.plugin_of(panel_insert_) : nullptr;
    std::string why = "this plug-in has no presets", id;
    bool ok = false, taken = false;
    if (plugin != nullptr && !preset_native_.empty()) {
        presets::ParamPreset p;
        p.name = name.trimmed().toStdString();
        p.group = kUserPresetGroup;
        p.params = preset_values(*plugin, preset_list_.keep, ctl_.values_of(panel_insert_));
        ok = preset_library_->save(preset_native_, p, replace, id, taken, why);
    }
    if (ok) {
        preset_last_[panel_insert_] = id;
        reloadPresets();
    }
    // The bar shows the reason next to the name and keeps it there.
    return {{QStringLiteral("ok"), ok},
            {QStringLiteral("taken"), taken},
            {QStringLiteral("why"), ok ? QString() : q(why)}};
}

QString InsertModel::deletePreset(const QString& id) {
    std::string why = "this plug-in has no presets";
    const bool ok = !preset_native_.empty() && preset_library_->remove(preset_native_, id.toStdString(), why);
    reloadPresets();
    return ok ? QString() : q(why);
}

}  // namespace sonora::ui
