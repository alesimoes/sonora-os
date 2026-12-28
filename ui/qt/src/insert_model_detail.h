// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the parts of InsertModel share (insert_model*.cpp): the maps a slot
// travels to QML as, and the words for a format, a bridge, a control and a
// channel count. Not for anything outside the model.
#pragma once

#include <QString>
#include <QVariantMap>
#include <string>

#include "insert_model.h"

namespace sonora::ui {

inline QString q(const std::string& s) { return QString::fromStdString(s); }

inline QVariantMap slot_map(const SlotView& v, int slot) {
    QVariantMap m;
    m.insert(QStringLiteral("present"), v.present);
    m.insert(QStringLiteral("letter"), q(slot_letter(slot)));
    m.insert(QStringLiteral("name"), q(v.name));
    m.insert(QStringLiteral("active"), v.active);
    m.insert(QStringLiteral("bypass"), v.bypass);
    m.insert(QStringLiteral("faulted"), v.faulted);
    m.insert(QStringLiteral("missing"), v.missing);
    m.insert(QStringLiteral("restarting"), v.restarting);
    m.insert(QStringLiteral("running"), v.running);
    m.insert(QStringLiteral("widens"), v.widens);
    m.insert(QStringLiteral("fault"), q(v.fault));
    m.insert(QStringLiteral("touchesUnmapped"), static_cast<qreal>(v.touches_unmapped));
    m.insert(QStringLiteral("touchesNote"),
             v.touches_unmapped == 0
                 ? QString()
                 : QStringLiteral("%1 parameter touches not mapped: the move was not recorded")
                       .arg(v.touches_unmapped));
    return m;
}

// Ids travel to QML as text: a 64-bit id does not fit a JS number.
inline QVariantMap with_key(QVariantMap m, const KeyView& k) {
    m.insert(QStringLiteral("keyCapable"), k.capable);
    m.insert(QStringLiteral("keyBus"), QString::number(k.bus));
    m.insert(QStringLiteral("keyMissing"), k.missing);
    m.insert(QStringLiteral("keyName"), q(k.name));
    return m;
}

inline const char* format_name(api::PluginFormat f) {
    return f == api::PluginFormat::Vst3 ? "VST3" : "LV2";
}

// ADR-0017 Y2: a Windows build running under Wine through yabridge is
// validated by its deadline, not the buffer trap, and costs a hop per
// block, so the operator is told which plug-ins those are.
inline QString runs_under(api::PluginBridge b) {
    return b == api::PluginBridge::Yabridge ? QStringLiteral("Windows (Wine)") : QString();
}

inline QString control_name(ParamControl c) {
    switch (c) {
        case ParamControl::Toggle: return QStringLiteral("toggle");
        case ParamControl::Choices: return QStringLiteral("choices");
        case ParamControl::Knob: break;
    }
    return QStringLiteral("knob");
}

inline QString channels_name(uint32_t n) {
    return n == 1 ? QStringLiteral("Mono") : n == 2 ? QStringLiteral("Stereo")
                                                    : QStringLiteral("%1 ch").arg(n);
}

// `sections` less the parameters the plug-in's faceplate says do not act now
// (FaceControl::enabled_key, among_key), for the units whose plain controls
// follow their faceplate (insert_model_faceplate.cpp).
QVariantList live_sections(const api::PluginInfo& plugin, const QVariantList& sections, const QVariantMap& values);

}  // namespace sonora::ui
