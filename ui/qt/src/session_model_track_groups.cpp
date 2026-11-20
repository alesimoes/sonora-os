// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track names and Pro Tools' Groups list on the session model: clicking
// and dragging names, the New Group dialog's OK, and what each row of the
// Groups list does. The work is EditController's (edit_track_selection.cpp,
// edit_group_list.cpp); a refusal here is held, because each of these is a
// deliberate act whose failure the operator must not miss.
#include <QVariantMap>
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
        int colour = -1;
        for (const int i : ctl_.group_members(static_cast<int>(g))) {
            members << i;
            if (colour < 0) colour = e.tracks[static_cast<std::size_t>(i)]->colour;
        }
        row[QStringLiteral("members")] = members;
        row[QStringLiteral("colour")] = colour < 0 ? 0 : colour;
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

QList<int> SessionModel::groupMembers(int group) const {
    QList<int> out;
    for (const int i : ctl_.group_members(group)) out << i;
    return out;
}

}  // namespace sonora::ui
