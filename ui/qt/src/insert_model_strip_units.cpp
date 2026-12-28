// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel's console units on the mixer strips (docs/design/
// console-channel section 7): for every AS Channel and AS Console EQ in a
// slot, the few values a strip draws, its response curve and its gain
// reduction. Built from the document and the latest telemetry, so it follows
// a session opening, and published only when something shown changed.
#include <chrono>

#include "insert_model.h"
#include "insert_model_detail.h"
#include "plugin_faceplate.h"

namespace sonora::ui {

namespace {

// Only what a strip or a slot shows.
const char* const kChannelKeys[] = {"hpf_freq", "lpf_freq", "order", "eq_in", "comp_in", "gate_in"};
const char* const kConsoleEqKeys[] = {"high_gain", "mid_freq", "mid_gain", "low_freq", "low_gain", "hpf_freq", "eq_in"};

QVariantMap strip_values(const InsertController& ctl, model::Id insert, const api::PluginInfo& plugin,
                         const char* const* keys, std::size_t count) {
    QVariantMap values;
    for (std::size_t i = 0; i < count; ++i) {
        QVariantMap now{{QStringLiteral("text"), QString()},
                        {QStringLiteral("position"), 0.0},
                        {QStringLiteral("step"), -1}};
        for (const api::PluginParam& p : plugin.params) {
            if (p.key != keys[i]) continue;
            const float v = ctl.value(insert, p);
            now.insert(QStringLiteral("text"), q(param_text(plugin, p, v)));
            now.insert(QStringLiteral("position"), param_position(p, v));
            now.insert(QStringLiteral("step"), param_step(p, v));
            break;
        }
        values.insert(QString::fromLatin1(keys[i]), now);
    }
    return values;
}

void add_readings(QVariantMap& unit, const api::PluginInfo& plugin, const api::PluginTelemetry* f) {
    QVariantList curve;
    bool gr_valid = false;
    double gr = 0.0;
    if (f != nullptr) {
        for (std::size_t i = 0; i < plugin.curves.size() && i < f->curves.size(); ++i)
            if (plugin.curves[i].id == "response")
                for (float y : f->curves[i]) curve << static_cast<qreal>(y);
        for (std::size_t i = 0; i < plugin.meters.size() && i < f->meters.size(); ++i) {
            if (plugin.meters[i].id != "gr" || (f->meter_mask & (1u << i)) == 0) continue;
            gr_valid = true;
            gr = f->meters[i];
        }
    }
    unit.insert(QStringLiteral("curve"), curve);
    unit.insert(QStringLiteral("grValid"), gr_valid);
    unit.insert(QStringLiteral("gr"), gr);
}

}  // namespace

void InsertModel::refreshStripUnits() {
    const uint64_t now = now_ns_ ? now_ns_()
                                 : static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                             std::chrono::steady_clock::now().time_since_epoch())
                                                             .count());
    QVariantList strips;
    unit_inserts_.clear();
    const int n = ctl_.strip_count();
    for (int t = 0; t < n; ++t) {
        QVariantList units;
        for (int s = 0; s < static_cast<int>(kInsertSlots); ++s) {
            const SlotView v = ctl_.slot(t, s);
            const api::PluginInfo* plugin = v.present ? ctl_.plugin_of(v.insert) : nullptr;
            const Faceplate* face = plugin != nullptr ? faceplate_for(*plugin) : nullptr;
            if (face == nullptr) continue;
            const bool channel = face->kind == "channel";
            if (!channel && face->kind != "consoleeq") continue;
            QVariantMap unit{{QStringLiteral("slot"), s},
                             {QStringLiteral("kind"), QString::fromStdString(face->kind)},
                             {QStringLiteral("active"), v.active && !v.faulted},
                             {QStringLiteral("bypass"), v.bypass}};
            unit.insert(QStringLiteral("values"),
                        channel ? strip_values(ctl_, v.insert, *plugin, kChannelKeys, std::size(kChannelKeys))
                                : strip_values(ctl_, v.insert, *plugin, kConsoleEqKeys, std::size(kConsoleEqKeys)));
            add_readings(unit, *plugin, ctl_.telemetry(v.insert, now));
            unit_inserts_.insert(v.insert);
            units << unit;
        }
        strips << QVariant(units);
    }
    if (strips == strip_units_) return;
    strip_units_ = std::move(strips);
    emit stripUnitsChanged();
}

void InsertModel::toggleStripSection(int strip, int slot, const QString& key) {
    const SlotView v = ctl_.slot(strip, slot);
    const api::PluginInfo* plugin = v.present ? ctl_.plugin_of(v.insert) : nullptr;
    if (plugin == nullptr) return;
    const std::string name = key.toStdString();
    for (const api::PluginParam& p : plugin->params) {
        if (p.key != name) continue;
        const float next = param_step(p, ctl_.value(v.insert, p)) == 1 ? 0 : 1;
        std::string why;
        // param_begin refuses while another control is being moved.
        bool ok = ctl_.param_begin(v.insert, why);
        if (ok) {
            ok = ctl_.param_set(v.insert, name, param_step_value(p, static_cast<int>(next)), why);
            std::string end_why;
            if (!ctl_.param_end(end_why) && ok) {
                ok = false;
                why = end_why;
            }
        }
        report(ok, why);
        refresh();
        refreshPanel();
        return;
    }
}

bool InsertModel::consoleModern() const { return settings_->collapsed("console", "modern"); }

void InsertModel::setConsoleModern(bool on) {
    if (on == consoleModern()) return;
    settings_->set_collapsed("console", "modern", on);
    emit consoleModernChanged();
}

}  // namespace sonora::ui
