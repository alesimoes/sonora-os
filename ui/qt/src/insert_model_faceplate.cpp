// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel: the hardware-style faceplate of the panel's plug-in
// (plugin_faceplate.h): its kind, and for a rack faceplate the table
// FaceplateRack.qml lays it out from.
#include <QColor>

#include "insert_model.h"
#include "plugin_face_marks.h"
#include "plugin_faceplate.h"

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
    for (const FaceControl& c : r.controls) {
        controls.append(control_map(c, plugin));
        covered.append(QString::fromLatin1(c.key));
    }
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
    m.insert(QStringLiteral("controls"), controls);
    m.insert(QStringLiteral("covered"), covered);
    return m;
}

}  // namespace

void InsertModel::refreshFaceplate(const api::PluginInfo* plugin) {
    const Faceplate* face = plugin != nullptr ? faceplate_for(*plugin) : nullptr;
    panel_faceplate_ = face != nullptr ? QString::fromStdString(face->kind) : QString();
    panel_native_ = face != nullptr ? QString::fromStdString(face->native) : QString();
    panel_face_spec_ = face != nullptr && face->rack != nullptr ? rack_map(*face->rack, *plugin) : QVariantMap();
    drum_kit_.show(panel_native_ == QStringLiteral("drumtrigger") ? panel_insert_ : kNoId,
                   ctl_.snapshot().edit.get());
}

}  // namespace sonora::ui
