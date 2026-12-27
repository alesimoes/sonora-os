// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a hand does on an aux return's strip beyond its fader drag: the wheel,
// the modifier clicks on solo and mute, a typed pan, and its volume
// automation (ADR-0027 §10). See send_model.h.
#include <algorithm>
#include <array>
#include <utility>

#include "automation_edit.h"
#include "fader_taper.h"
#include "group_modifier.h"
#include "send_model.h"
#include "session_model.h"
#include "strip_solo.h"

namespace sonora::ui {

using namespace model;

namespace {

constexpr std::array<std::pair<const char*, AutomationMode>, 7> kModes{{
    {"Off", AutomationMode::Off},
    {"Read", AutomationMode::Read},
    {"Touch", AutomationMode::Touch},
    {"Latch", AutomationMode::Latch},
    {"Write", AutomationMode::Write},
    {"Trim", AutomationMode::Trim},
    {"Write/Trim", AutomationMode::WriteTrim},
}};

}  // namespace

QString SendModel::modeName(AutomationMode mode) {
    for (const auto& m : kModes) {
        if (m.second == mode) return QString::fromLatin1(m.first);
    }
    return QStringLiteral("Read");
}

// --- solo and mute ---

void SendModel::auxSoloClick(int bus, int modifiers) {
    if (bus < 0 || bus >= ctl_.bus_count()) return;
    const AuxView v = ctl_.aux(bus);
    std::string why;
    if (overrideGroup(modifiers)) {
        report(toggle_bus_alone(ctl_.document(), v.id, BusSwitch::Solo, why), why);
    } else if (modifiers & Qt::ControlModifier) {
        // No switch to show: another strip's solo never mutes a return
        // (ADR-0024 §4), so there is nothing to turn on or off.
        report(false, "\"" + v.name + "\" is an aux return: no solo ever mutes it, so it is "
                      "always solo safe");
    } else if (modifiers & Qt::AltModifier) {
        report(set_every_bus(ctl_.document(), BusSwitch::Solo, !v.solo, why), why);
    } else if (modifiers & Qt::ShiftModifier) {
        report(solo_only(ctl_.document(), v.id, why), why);
    } else {
        toggleAuxSolo(bus);
    }
}

void SendModel::auxMuteClick(int bus, int modifiers) {
    if (bus < 0 || bus >= ctl_.bus_count()) return;
    const AuxView v = ctl_.aux(bus);
    std::string why;
    if (overrideGroup(modifiers)) {
        report(toggle_bus_alone(ctl_.document(), v.id, BusSwitch::Mute, why), why);
    } else if (modifiers & Qt::AltModifier) {
        report(set_every_bus(ctl_.document(), BusSwitch::Mute, !v.mute, why), why);
    } else {
        toggleAuxMute(bus);
    }
}

// --- pan ---

bool SendModel::setAuxPanText(int bus, const QString& text) {
    float pan = 0.0f;
    std::string why;
    if (!parse_pan_text(text.toStdString(), pan, why)) return report(false, why);
    return report(ctl_.set_bus_pan(bus, pan, why), why);
}

void SendModel::resetAuxPan(int bus) {
    std::string why;
    report(ctl_.set_bus_pan(bus, 0.0f, why), why);
}

// --- the wheel ---

void SendModel::wheelAuxRide(int bus, qreal dy, qreal travel, bool fine) {
    if (wheel_bus_ != bus || ride_ != Ride::Aux) {
        endAuxWheel();
        // A mouse hold is not the wheel's to take over.
        if (ride_ != Ride::None) return;
        beginAuxRide(bus);
        if (ride_ == Ride::Aux) wheel_bus_ = bus;
    }
    // Without a ride (no live path, or a grouped bus) the notch is a
    // SetBusMix of its own.
    auxFaderDrag(bus, dy, travel, fine);
    if (wheel_bus_ == bus) wheel_timer_.start(kWheelHoldMs);
}

void SendModel::endAuxWheel() {
    wheel_timer_.stop();
    if (wheel_bus_ < 0) return;
    wheel_bus_ = -1;
    if (ride_ == Ride::Aux) finishRide(true);
}

// --- automation ---

bool SendModel::setAuxAutomation(int bus, const QString& mode) {
    // Latch and Write hold a ride past the hand's release, and the engine
    // puts a return's fader back to the document on any mix edit made
    // meanwhile, which the pass would write as a jump. Not offered until it
    // holds a return as it holds a track.
    std::string why;
    for (const auto& m : kModes) {
        if (mode != QLatin1String(m.first)) continue;
        if (m.second != AutomationMode::Off && m.second != AutomationMode::Read &&
            m.second != AutomationMode::Touch) {
            break;
        }
        return report(ctl_.set_bus_automation(bus, m.second, why), why);
    }
    return report(false, "an aux return's automation is Off, Read or Touch, not " +
                             mode.toStdString());
}

bool SendModel::auxPassWrites(Id bus) const {
    if (!toucher_ || !session_.transportOverlay().rolling) return false;
    const BusMix* m = ctl_.snapshot().mix.find_bus(bus);
    return m != nullptr && (m->automation == AutomationMode::Touch ||
                            m->automation == AutomationMode::Latch ||
                            m->automation == AutomationMode::Write);
}

void SendModel::refreshAuxLanes() {
    const Snapshot& s = ctl_.snapshot();
    const TransportOverlay& t = session_.transportOverlay();
    const Frames at = t.rolling ? t.playhead : session_.controller().selection().insertion;
    AutomationLane volume;
    volume.param = AutomationParam::Volume;
    QVariantList lanes;
    // The document may be a step ahead of `auxes_` when the playhead moves.
    const int shown = std::min(static_cast<int>(auxes_.size()), ctl_.bus_count());
    for (int b = 0; b < shown; ++b) {
        const Bus& bus = s.edit->buses[static_cast<std::size_t>(b)];
        const BusMix* m = s.mix.find_bus(bus.id);
        const AutomationLane* lane = find_lane(bus.automation, volume);
        const bool plays = lane != nullptr && !lane->points.empty() &&
                           (m == nullptr || m->automation != AutomationMode::Off);
        // The cap's value, a ride's included. A fader at its floor is silence
        // whatever the offset (ADR-0373 §6).
        const float base = auxes_[b].toMap().value(QStringLiteral("gainDb")).toFloat();
        float db = base;
        if (plays && base > kMinGainDb) {
            db = std::clamp(base + lane_value_at(lane, at, 0.0f), kMinGainDb, kMaxGainDb);
        }
        QVariantMap row;
        row.insert(QStringLiteral("plays"), plays);
        row.insert(QStringLiteral("gainDb"), db);
        row.insert(QStringLiteral("gainText"), QString::fromStdString(gain_text(db)));
        lanes.append(row);
    }
    if (lanes == aux_lanes_) return;
    aux_lanes_ = lanes;
    emit auxLanesChanged();
}

}  // namespace sonora::ui
