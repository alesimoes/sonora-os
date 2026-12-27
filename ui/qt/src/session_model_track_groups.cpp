// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track names and Pro Tools' Groups list on the session model: clicking
// and dragging names, the New Group dialog's OK, and what each row of the
// Groups list does. The work is EditController's (edit_track_selection.cpp,
// edit_group_list.cpp); a refusal here is held, because each of these is a
// deliberate act whose failure the operator must not miss.
#include <QVariantMap>
#include <algorithm>
#include <utility>

#include "model_access.h"
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

namespace {

constexpr std::uint8_t kMixLinks = kGroupVolume | kGroupMute | kGroupSolo | kGroupArm;

QString kind_of(std::uint8_t attrs) {
    const bool edit = (attrs & kGroupEdit) != 0;
    const bool mix = (attrs & kMixLinks) != 0;
    return edit && mix ? QStringLiteral("Edit/Mix") : edit ? QStringLiteral("Edit")
                                                           : QStringLiteral("Mix");
}

}  // namespace

bool SessionModel::held(bool ok, const std::string& why) {
    if (!ok && !why.empty()) emit heldNotice(q(why));
    return run(ok, why);
}

void SessionModel::clickTrack(int index, int modifiers) {
    ctl_.click_track(index, (modifiers & Qt::ShiftModifier) != 0,
                     (modifiers & Qt::ControlModifier) != 0);
    sync();
}

bool SessionModel::dropTracks(int track, int before) {
    const QList<int> chosen = selectedTracksFor(track);
    std::vector<int> moved(chosen.begin(), chosen.end());
    std::string why;
    const bool ok = trackCommand([&](std::string& w) { return ctl_.move_tracks(moved, before, w); },
                                 ctl_.dropped_order(moved, before), why);
    if (!ok && !why.empty()) emit heldNotice(q(why));
    sync();
    return ok;
}

namespace {

int group_colour(const EditController& c, int group) {
    for (const int i : c.group_members(group)) {
        return c.snapshot().edit->tracks[static_cast<std::size_t>(i)]->colour;
    }
    for (const int b : c.group_bus_members(group)) {
        const std::uint8_t colour = c.snapshot().edit->buses[static_cast<std::size_t>(b)].colour;
        if (colour != kNoBusColour) return colour;
    }
    return 0;
}

}  // namespace

QVariantList SessionModel::groupsOfTrack(int track) const {
    QVariantList out;
    const auto& groups = ctl_.snapshot().edit->groups;
    for (const int g : ctl_.groups_of_track(track)) {
        const Group& group = groups[static_cast<std::size_t>(g)];
        QVariantMap tag;
        tag[QStringLiteral("group")] = g;
        tag[QStringLiteral("name")] = QString::fromStdString(group.name);
        tag[QStringLiteral("colour")] = group_colour(ctl_, g);
        tag[QStringLiteral("active")] = group.active;
        out << tag;
    }
    return out;
}

QVariantList SessionModel::trackGroupTags() const {
    QVariantList out;
    const int n = static_cast<int>(ctl_.snapshot().edit->tracks.size());
    for (int i = 0; i < n; ++i) out << QVariant(groupsOfTrack(i));
    return out;
}

bool SessionModel::anyGroupTagged() const {
    const int n = static_cast<int>(ctl_.snapshot().edit->tracks.size());
    for (int i = 0; i < n; ++i) {
        if (!groupsOfTrack(i).isEmpty()) return true;
    }
    return false;
}

bool SessionModel::editGroup(int group, const QString& name, const QList<int>& members) {
    std::string why;
    return held(ctl_.edit_group(group, name.toStdString(),
                                std::vector<int>(members.begin(), members.end()), why),
                why);
}

bool SessionModel::setGroupMembers(int group, const QList<int>& members) {
    return editGroup(group, QString(), members);
}

QVariantList SessionModel::groupList() const {
    QVariantList out;
    const EditState& e = *ctl_.snapshot().edit;
    for (std::size_t g = 0; g < e.groups.size(); ++g) {
        const Group& group = e.groups[g];
        QVariantMap row;
        row[QStringLiteral("name")] = QString::fromStdString(group.name);
        row[QStringLiteral("active")] = group.active;
        row[QStringLiteral("kind")] = kind_of(group.attrs);
        QVariantList members;
        for (const int i : ctl_.group_members(static_cast<int>(g))) members << i;
        QVariantList buses;
        for (const int b : ctl_.group_bus_members(static_cast<int>(g))) buses << b;
        row[QStringLiteral("members")] = members;
        row[QStringLiteral("buses")] = buses;
        row[QStringLiteral("colour")] = group_colour(ctl_, static_cast<int>(g));
        out << row;
    }
    return out;
}

bool SessionModel::createGroup(const QString& name, const QString& kind, const QStringList& attrs,
                               int colour) {
    static const std::pair<const char*, std::uint8_t> kAttrs[] = {{"volume", kGroupVolume},
                                                                   {"mute", kGroupMute},
                                                                   {"solo", kGroupSolo},
                                                                   {"record", kGroupArm},
                                                                   {"selection", kGroupSelection}};
    std::uint8_t bits = 0;
    const bool mix = kind != QLatin1String("edit");
    for (const auto& a : kAttrs) {
        const bool mix_only = a.second != kGroupSelection;
        if (attrs.contains(QLatin1String(a.first)) && (mix || !mix_only)) bits |= a.second;
    }
    if (kind != QLatin1String("mix")) bits |= kGroupEdit;
    std::string why;
    // The dialog says why inside itself and stays open.
    return run(ctl_.group_track_list(ctl_.selected_tracks(), name.toStdString(), bits, colour, why),
                why);
}

bool SessionModel::setGroupActive(int group, bool active) {
    std::string why;
    return held(ctl_.set_group_active(group, active, why), why);
}

bool SessionModel::renameGroup(int group, const QString& name) {
    std::string why;
    return held(ctl_.rename_group(group, name.toStdString(), why), why);
}

bool SessionModel::deleteGroup(int group) {
    std::string why;
    return held(ctl_.remove_group(group, why), why);
}

bool SessionModel::colourGroup(int group, int colour) {
    std::string why;
    return held(ctl_.colour_group(group, colour, why), why);
}

bool SessionModel::routeGroup(int group, bool asReturn) {
    std::string why;
    return held(ctl_.route_group(group, asReturn, why), why);
}

bool SessionModel::selectGroup(int group) {
    const bool ok = ctl_.select_tracks(ctl_.group_members(group));
    sync();
    return ok;
}

QVariantList SessionModel::groupsOfBus(int bus) const {
    QVariantList out;
    const auto& groups = ctl_.snapshot().edit->groups;
    for (const int g : ctl_.groups_of_bus(bus)) {
        const Group& group = groups[static_cast<std::size_t>(g)];
        QVariantMap tag;
        tag[QStringLiteral("group")] = g;
        tag[QStringLiteral("name")] = QString::fromStdString(group.name);
        tag[QStringLiteral("colour")] = group_colour(ctl_, g);
        tag[QStringLiteral("active")] = group.active;
        out << tag;
    }
    return out;
}

QVariantList SessionModel::busChoices(int group) const {
    QVariantList out;
    const EditState& e = *ctl_.snapshot().edit;
    const std::vector<int> in = ctl_.group_bus_members(group);
    for (std::size_t b = 0; b < e.buses.size(); ++b) {
        if (e.buses[b].implicit) continue;
        QVariantMap row;
        row[QStringLiteral("bus")] = static_cast<int>(b);
        row[QStringLiteral("name")] = QString::fromStdString(e.buses[b].name);
        row[QStringLiteral("member")] =
            std::find(in.begin(), in.end(), static_cast<int>(b)) != in.end();
        out << row;
    }
    return out;
}

bool SessionModel::setBusInGroup(int group, int bus, bool in) {
    std::string why;
    return held(ctl_.set_bus_in_group(group, bus, in, why), why);
}

bool SessionModel::setBusColour(int bus, int colour) {
    std::string why;
    return held(ctl_.set_bus_colour(bus, colour, why), why);
}

bool SessionModel::editGroupStrips(int group, const QString& name, const QList<int>& tracks,
                                   const QList<int>& buses) {
    std::string why;
    const std::vector<int> bus_list(buses.begin(), buses.end());
    return held(ctl_.edit_group(group, name.toStdString(),
                                std::vector<int>(tracks.begin(), tracks.end()), why, &bus_list),
                why);
}

QList<int> SessionModel::groupHiddenBuses() const {
    QList<int> out;
    const auto& buses = ctl_.snapshot().edit->buses;
    for (std::size_t b = 0; b < buses.size(); ++b) {
        if (hidden_buses_.count(buses[b].id) != 0) out << static_cast<int>(b);
    }
    return out;
}

void SessionModel::setBusesHidden(const QList<int>& indices, bool hidden) {
    const auto& buses = ctl_.snapshot().edit->buses;
    bool changed = false;
    for (const int b : indices) {
        if (b < 0 || b >= static_cast<int>(buses.size())) continue;
        const Id id = buses[static_cast<std::size_t>(b)].id;
        changed |= hidden ? hidden_buses_.insert(id).second : hidden_buses_.erase(id) != 0;
    }
    if (changed) emit groupHiddenBusesChanged();
}

void SessionModel::showAllBuses() {
    if (hidden_buses_.empty()) return;
    hidden_buses_.clear();
    emit groupHiddenBusesChanged();
}

QList<int> SessionModel::groupMembers(int group) const {
    QList<int> out;
    for (const int i : ctl_.group_members(group)) out << i;
    return out;
}

}  // namespace sonora::ui
