// SPDX-License-Identifier: GPL-3.0-or-later
//
// Groups in the Mix window (ADR-0041): what the strips and the group buttons
// read, the group operations, and the other members of a group following a
// fader ride. See mix_model.h.
#include <QList>
#include <QStringList>
#include <algorithm>
#include <utility>

#include "fader_taper.h"
#include "mix_model.h"
#include "session_model.h"
#include "sonora/model/groups.h"

namespace sonora::ui {

QList<int> MixModel::trackGroups() const {
    QList<int> out;
    const EditController& c = session_.controller();
    const int n = session_.trackCount();
    for (int i = 0; i < n; ++i) out << c.group_index(i);
    return out;
}

QStringList MixModel::groupNames() const {
    QStringList out;
    for (const model::Group& g : session_.controller().snapshot().edit->groups) {
        out << QString::fromStdString(g.name);
    }
    return out;
}

QList<bool> MixModel::groupSuspended() const {
    QList<bool> out;
    for (const model::Group& g : session_.controller().snapshot().edit->groups) {
        out << !g.active;
    }
    return out;
}

QStringList MixModel::groupSummaries() const {
    QStringList out;
    for (const model::Group& g : session_.controller().snapshot().edit->groups) {
        QStringList linked;
        if (g.attrs & model::kGroupVolume) {
            linked << (g.relative ? QStringLiteral("Volume (Relative)")
                                  : QStringLiteral("Volume (Absolute)"));
        }
        if (g.attrs & model::kGroupMute) linked << QStringLiteral("Mute");
        if (g.attrs & model::kGroupSolo) linked << QStringLiteral("Solo");
        if (g.attrs & model::kGroupArm) linked << QStringLiteral("Arm");
        if (g.attrs & model::kGroupSelection) linked << QStringLiteral("Selection");
        if (g.attrs & model::kGroupEdit) linked << QStringLiteral("Edit");
        out << linked.join(QStringLiteral(", ")) + (g.active ? QString() : QStringLiteral(" (suspended)"));
    }
    return out;
}

bool MixModel::groupSelected(const QString& name) {
    std::string why;
    EditController& c = session_.controller();
    return session_.reportEdit(
        c.group_track_list(
            c.selected_tracks(), name.toStdString(),
            model::kGroupVolume | model::kGroupMute | model::kGroupSolo | model::kGroupArm, -1, why),
        why);
}

bool MixModel::dissolveGroup(int track) {
    std::string why;
    return session_.reportEdit(session_.controller().dissolve_group(track, why), why);
}

bool MixModel::suspendGroup(int track) {
    std::string why;
    return session_.reportEdit(session_.controller().toggle_group_suspend(track, why), why);
}

bool MixModel::setGroupRelative(int track, bool relative) {
    std::string why;
    return session_.reportEdit(session_.controller().set_group_relative(track, relative, why),
                               why);
}

bool MixModel::toggleGroupAttribute(int track, const QString& attribute) {
    static const std::pair<const char*, std::uint8_t> kinds[] = {{"volume", model::kGroupVolume},
                                                                  {"mute", model::kGroupMute},
                                                                  {"solo", model::kGroupSolo},
                                                                  {"arm", model::kGroupArm}};
    for (const auto& k : kinds) {
        if (attribute != QLatin1String(k.first)) continue;
        std::string why;
        return session_.reportEdit(session_.controller().toggle_group_attribute(track, k.second, why),
                                   why);
    }
    return session_.reportEdit(false, "a group links volume, mute, solo or arm, not " +
                                          attribute.toStdString());
}

void MixModel::beginPeers(int track) {
    ride_peers_.clear();
    bus_peers_.clear();
    if (track < 0 || track >= session_.trackCount()) return;
    const model::EditState& edit = *session_.controller().snapshot().edit;
    const model::Id leader = session_.trackId(track);
    for (const model::Id id : model::group_peers(edit, leader, model::kGroupVolume)) {
        const int index = session_.trackIndex(id);
        if (index < 0 || index == track) continue;
        RidePeer p{index, id, session_.stripGain(index), session_.stripGain(index), false,
                   model::peer_volume_mode(edit, leader, id)};
        // A peer the engine does not have still follows the saved SetMix.
        if (live(index)) {
            sender_(static_cast<uint32_t>(index), api::ParamId::Gain, fader_linear_gain(p.from_db),
                    api::Gesture::Touch);
            p.touched = true;
        }
        ride_peers_.push_back(p);
    }
    if (!bus_sender_) return;
    for (const model::Id id : model::group_bus_peers(edit, leader, model::kGroupVolume)) {
        if (const model::BusMix* m = session_.controller().snapshot().mix.find_bus(id)) {
            bus_peers_.push_back({id, m->gain_db, model::peer_volume_mode(edit, leader, id)});
        }
    }
}

void MixModel::movePeers(float db) {
    for (const BusRidePeer& p : bus_peers_) {
        const float g = std::clamp(
            model::group_follow_gain(p.mode, p.from_db, ride_from_db_, db),
            std::min(kFaderSilenceDb, p.from_db), std::max(kFaderMaxDb, p.from_db));
        bus_sender_(p.id, fader_linear_gain(g));
    }
    for (RidePeer& p : ride_peers_) {
        if (!p.touched || session_.trackIndex(p.id) != p.index) continue;
        const float g = std::clamp(
            model::group_follow_gain(p.mode, p.from_db, ride_from_db_, db),
            std::min(kFaderSilenceDb, p.from_db), std::max(kFaderMaxDb, p.from_db));
        p.last_db = g;
        sender_(static_cast<uint32_t>(p.index), api::ParamId::Gain, fader_linear_gain(g),
                api::Gesture::Move);
        ++live_steps_;
    }
}

void MixModel::restoreBusPeers() {
    for (const BusRidePeer& p : bus_peers_) {
        if (const model::BusMix* m = session_.controller().snapshot().mix.find_bus(p.id)) {
            bus_sender_(p.id, fader_linear_gain(m->gain_db));
        }
    }
}

void MixModel::releasePeers(bool to_document) {
    if (to_document) restoreBusPeers();
    for (RidePeer& p : ride_peers_) {
        if (!p.touched && !to_document) continue;
        if (!live(p.index)) continue;
        // A dropped ride puts the engine back to the document's value for
        // whatever track now sits at the index it touched.
        const float db = to_document && p.index < session_.trackCount()
                             ? session_.stripGain(p.index)
                             : p.last_db;
        sender_(static_cast<uint32_t>(p.index), api::ParamId::Gain, fader_linear_gain(db),
                api::Gesture::Release);
        p.touched = false;
    }
}

}  // namespace sonora::ui
