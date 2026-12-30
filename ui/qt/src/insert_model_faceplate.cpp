// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel: the hardware-style faceplate of the panel's plug-in
// (plugin_faceplate.h): its kind, and for a rack faceplate the table
// FaceplateRack.qml lays it out from.
#include <QColor>

#include <algorithm>
#include <string>

#include "cabinet_catalog_map.h"
#include "insert_model.h"
#include "insert_model_detail.h"
#include "plugin_face_marks.h"
#include "plugin_faceplate.h"
#include "plugin_offer.h"

namespace sonora::ui {

namespace {

QVariantMap control_map(const FaceControl& c, const api::PluginInfo& plugin) {
    QVariantMap one;
    one.insert(QStringLiteral("key"), QString::fromLatin1(c.key));
    one.insert(QStringLiteral("label"), QString::fromLatin1(c.label));
    one.insert(QStringLiteral("kind"), QString::fromLatin1(face_control_letter(c.kind)));
    one.insert(QStringLiteral("row"), c.row);
    one.insert(QStringLiteral("enabledKey"), QString::fromLatin1(c.enabled_key));
    one.insert(QStringLiteral("enabledStep"), c.enabled_step);
    one.insert(QStringLiteral("amongKey"), QString::fromLatin1(c.among_key));
    QVariantList among;
    for (int step : c.among) among.append(step);
    one.insert(QStringLiteral("among"), among);
    one.insert(QStringLiteral("fromKey"), QString::fromLatin1(c.from_key));
    one.insert(QStringLiteral("fromPosition"), c.from_position);
    one.insert(QStringLiteral("band"), c.band);
    one.insert(QStringLiteral("column"), c.column);
    one.insert(QStringLiteral("invert"), c.invert);
    QStringList marks;
    const bool own = c.marks.empty() && c.kind == FaceControlKind::BigKnob;
    for (const std::string& mark : own ? face_marks(plugin, c.key) : c.marks)
        marks.append(QString::fromStdString(mark));
    one.insert(QStringLiteral("marks"), marks);
    return one;
}

QVariantMap rack_map(const FaceRack& r, const api::PluginInfo& plugin) {
    QVariantMap m;
    m.insert(QStringLiteral("product"), QString::fromLatin1(r.product));
    m.insert(QStringLiteral("line"), QString::fromLatin1(r.line));
    m.insert(QStringLiteral("top"), QColor::fromRgba(r.top));
    m.insert(QStringLiteral("bottom"), QColor::fromRgba(r.bottom));
    m.insert(QStringLiteral("ink"), QColor::fromRgba(r.ink));
    m.insert(QStringLiteral("finish"), QString::fromLatin1(r.finish));
    m.insert(QStringLiteral("units"), r.units);
    m.insert(QStringLiteral("look"), QString::fromLatin1(r.look));
    m.insert(QStringLiteral("meter"), r.meter);
    // The master finisher draws two gain-reduction bars, the compressor's and
    // the ceiling's, never summed (ADR-0356); it has no single meter.
    m.insert(QStringLiteral("twinGr"), std::string(r.native) == "finisher");
    m.insert(QStringLiteral("readout"), QString::fromLatin1(r.readout));
    m.insert(QStringLiteral("bar"), QString::fromLatin1(r.bar));
    m.insert(QStringLiteral("curve"), QString::fromLatin1(r.curve));
    m.insert(QStringLiteral("trigger"), QString::fromLatin1(r.trigger));
    m.insert(QStringLiteral("warning"), QString::fromLatin1(r.warning));
    m.insert(QStringLiteral("warningText"), QString::fromLatin1(r.warning_text));
    QVariantList controls;
    QStringList covered;
    bool simple = false;
    for (const FaceControl& c : r.controls) {
        // An advanced one stays in the list under the panel.
        if (c.advanced) {
            simple = true;
            continue;
        }
        controls.append(control_map(c, plugin));
        covered.append(QString::fromLatin1(c.key));
    }
    m.insert(QStringLiteral("simple"), simple);
    // The second unit: a tab a band, and each band's own controls.
    QVariantList tabs, detail;
    for (const FaceBandTab& t : r.tabs) {
        tabs.append(QVariantMap{{QStringLiteral("band"), t.band},
                                {QStringLiteral("tag"), QString::fromLatin1(t.tag)},
                                {QStringLiteral("name"), QString::fromLatin1(t.name)},
                                {QStringLiteral("meter"), QString::fromLatin1(t.meter)}});
    }
    for (const FaceControl& c : r.detail) {
        detail.append(control_map(c, plugin));
        covered.append(QString::fromLatin1(c.key));
    }
    m.insert(QStringLiteral("tabs"), tabs);
    m.insert(QStringLiteral("detail"), detail);
    // The title strip's menu carries it (InsertPanel.qml), not the list under the panel.
    covered.append(QStringLiteral("quality"));
    // Retired ids (FaceRack::retired) are not listed as knobs that do nothing.
    for (const char* key : r.retired) covered.append(QString::fromLatin1(key));
    const bool whole = std::all_of(r.variant_params.begin(), r.variant_params.end(), [&](const char* key) {
        return std::any_of(plugin.params.begin(), plugin.params.end(),
                           [&](const api::PluginParam& p) { return p.key == key; });
    });
    for (const char* key : r.variant_params) covered.append(QString::fromLatin1(key));
    m.insert(QStringLiteral("variant"), whole ? QString::fromLatin1(r.variant) : QString());
    m.insert(QStringLiteral("variantKey"), QString::fromLatin1(r.variant_key));
    m.insert(QStringLiteral("variantFrom"), r.variant_from);
    // Both variants name cabinets: AS Cab's own, and a head's usual partner.
    if (r.variant[0] != '\0') m.insert(QStringLiteral("cabinets"), cabinet_catalog_map());
    m.insert(QStringLiteral("controls"), controls);
    m.insert(QStringLiteral("covered"), covered);
    return m;
}

bool face_control_live(const FaceControl& c, const QVariantMap& values) {
    // A parameter the insert does not report (no step) hides nothing but
    // what names one of its steps.
    const auto step = [&](const char* key) {
        const QVariantMap now = values.value(QString::fromLatin1(key)).toMap();
        return now.isEmpty() ? -1 : now.value(QStringLiteral("step")).toInt();
    };
    if (c.enabled_key[0] != '\0' && step(c.enabled_key) >= 0 && step(c.enabled_key) != c.enabled_step) return false;
    if (c.among_key[0] == '\0' || step(c.among_key) < 0) return true;
    return std::find(c.among.begin(), c.among.end(), step(c.among_key)) != c.among.end();
}

// Whether an AS Amp's parameters have it play a cabinet: "cab" on, and either
// "head_on" off or a head for a voice (amp.h).
bool amp_plays_cabinet(const InsertController& ctl, model::Id insert, const api::PluginInfo& plugin) {
    const auto step = [&](const char* key) {
        for (const api::PluginParam& p : plugin.params)
            if (p.key == key) return param_step(p, ctl.value(insert, p));
        return -1;
    };
    constexpr int kFirstHead = 5;  // amp::Voice::Razor
    return step("cab") == 1 && (step("head_on") == 0 || step("voice") >= kFirstHead);
}

}  // namespace

QVariantMap InsertModel::otherCabinet(bool head_off) const {
    if (!panelOpen()) return {};
    for (int s = 0; s < static_cast<int>(model::kInsertSlots); ++s) {
        const SlotView v = ctl_.slot(panel_track_, s);
        if (s == panel_slot_ || !v.present || !v.active || v.bypass || v.faulted) continue;
        const api::PluginInfo* plugin = ctl_.plugin_of(v.insert);
        if (plugin == nullptr) continue;
        const bool cab = is_native_plugin(*plugin, "cab", "AS Cab") && (head_off || s > panel_slot_);
        const bool amp = is_native_plugin(*plugin, "amp", "AS Amp") && amp_plays_cabinet(ctl_, v.insert, *plugin);
        if (cab || amp)
            return {{QStringLiteral("slot"), s},
                    {QStringLiteral("name"), cab ? QStringLiteral("AS Cab") : QStringLiteral("AS Amp")}};
    }
    return {};
}

QVariantList live_sections(const api::PluginInfo& plugin, const QVariantList& sections, const QVariantMap& values) {
    const Faceplate* face = faceplate_for(plugin);
    if (face == nullptr || face->rack == nullptr) return sections;
    // Only a unit with an Advanced list: what does not apply now is not in it.
    const bool simple = std::any_of(face->rack->controls.begin(), face->rack->controls.end(),
                                    [](const FaceControl& c) { return c.advanced; });
    if (!simple) return sections;
    QStringList away;
    for (const FaceControl& c : face->rack->controls)
        if (!face_control_live(c, values)) away.append(QString::fromLatin1(c.key));
    for (const char* key : face->rack->retired) away.append(QString::fromLatin1(key));
    QVariantList out;
    for (const QVariant& s : sections) {
        QVariantMap section = s.toMap();
        QVariantList kept;
        for (const QVariant& each : section.value(QStringLiteral("params")).toList())
            if (!away.contains(each.toMap().value(QStringLiteral("key")).toString())) kept.append(each);
        if (kept.isEmpty()) continue;
        section.insert(QStringLiteral("params"), kept);
        out.append(section);
    }
    return out;
}

void InsertModel::refreshFaceplate(const api::PluginInfo* plugin) {
    const Faceplate* face = plugin != nullptr ? faceplate_for(*plugin) : nullptr;
    panel_faceplate_ = face != nullptr ? QString::fromStdString(face->kind) : QString();
    panel_native_ = face != nullptr ? QString::fromStdString(face->native) : QString();
    panel_face_spec_ = face != nullptr && face->rack != nullptr ? rack_map(*face->rack, *plugin) : QVariantMap();
    drum_kit_.show(panel_native_ == QStringLiteral("drumtrigger") ? panel_insert_ : kNoId,
                   ctl_.snapshot().edit.get());
}

}  // namespace sonora::ui
