// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pro Tools' Groups list on the Edit controller (ADR-0041): a group
// switched on or off, renamed, deleted, its members recoloured, and a new
// aux bus fed from every member, by sends or by routing their outputs (a
// submix). Each is one undo step, and a refusal names what stood in the way
// so nothing is half done.
#include <algorithm>

#include "edit_controller.h"
#include "sonora/model/groups.h"

namespace sonora::ui {

using namespace model;

namespace {

SetGroup as_set(const Group& g) {
    SetGroup op;
    op.group = g.id;
    op.name = g.name;
    op.members = g.members;
    op.attrs = g.attrs;
    op.relative = g.relative;
    op.active = g.active;
    return op;
}

std::string trimmed(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

// "Bus 1", "Bus 2", ...: the first number no bus is named with, as
// SendController names a new bus, so a group's aux reads like any other.
std::string free_bus_name(const EditState& e) {
    for (int n = 1;; ++n) {
        const std::string name = "Bus " + std::to_string(n);
        const bool taken = std::any_of(e.buses.begin(), e.buses.end(),
                                       [&](const Bus& b) { return b.name == name; });
        if (!taken) return name;
    }
}

int free_send_slot(const TrackEdit& t) {
    for (int s = 0; s < kSendSlots; ++s) {
        const bool used = std::any_of(t.sends.begin(), t.sends.end(),
                                      [s](const Send& x) { return x.slot == s; });
        if (!used) return s;
    }
    return -1;
}

bool no_group(int group, std::size_t count, std::string& why) {
    if (group >= 0 && group < static_cast<int>(count)) return false;
    why = "there is no group " + std::to_string(group + 1);
    return true;
}

}  // namespace

std::vector<int> EditController::group_members(int group) const {
    const auto& groups = snapshot().edit->groups;
    if (group < 0 || group >= static_cast<int>(groups.size())) return {};
    return group_positions(*snapshot().edit, groups[static_cast<std::size_t>(group)]);
}

std::vector<int> EditController::groups_of_track(int index) const {
    std::vector<int> out;
    const TrackEdit* t = track(index);
    if (t == nullptr) return out;
    const auto& groups = snapshot().edit->groups;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const auto& m = groups[g].members;
        if (std::find(m.begin(), m.end(), t->id) != m.end()) out.push_back(static_cast<int>(g));
    }
    return out;
}

bool EditController::edit_group(int group, const std::string& name_in,
                                const std::vector<int>& tracks, std::string& why,
                                const std::vector<int>* buses) {
    const auto& groups = snapshot().edit->groups;
    if (no_group(group, groups.size(), why)) return false;
    SetGroup op = as_set(groups[static_cast<std::size_t>(group)]);
    std::vector<int> sorted = tracks;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    op.members.clear();
    for (const int i : sorted) {
        if (track(i) == nullptr) {
            why = "there is no track " + std::to_string(i + 1);
            return false;
        }
        op.members.push_back(track(i)->id);
    }
    const std::vector<Bus>& all = snapshot().edit->buses;
    if (buses == nullptr) {
        for (const int b : group_bus_members(group)) {
            op.members.push_back(all[static_cast<std::size_t>(b)].id);
        }
    } else {
        std::vector<int> wanted = *buses;
        std::sort(wanted.begin(), wanted.end());
        wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
        for (const int b : wanted) {
            if (b < 0 || b >= static_cast<int>(all.size())) {
                why = "that bus is gone";
                return false;
            }
            op.members.push_back(all[static_cast<std::size_t>(b)].id);
        }
    }
    if (op.members.size() < 2) {
        why = "a group needs two or more tracks or buses; dissolve \"" + op.name + "\" instead";
        return false;
    }
    const std::string name = trimmed(name_in);
    if (!name.empty() && name != op.name) {
        for (std::size_t g = 0; g < groups.size(); ++g) {
            if (static_cast<int>(g) != group && groups[g].name == name) {
                why = "another group is already named \"" + name + "\"";
                return false;
            }
        }
        op.name = name;
    }
    if (op.members == groups[static_cast<std::size_t>(group)].members &&
        op.name == groups[static_cast<std::size_t>(group)].name) {
        return true;
    }
    return submit(op, why);
}

bool EditController::set_group_active(int group, bool active, std::string& why) {
    const auto& groups = snapshot().edit->groups;
    if (no_group(group, groups.size(), why)) return false;
    SetGroup op = as_set(groups[static_cast<std::size_t>(group)]);
    if (op.active == active) return true;
    op.active = active;
    return submit(op, why);
}

bool EditController::rename_group(int group, const std::string& name_in, std::string& why) {
    const auto& groups = snapshot().edit->groups;
    if (no_group(group, groups.size(), why)) return false;
    const std::string name = trimmed(name_in);
    if (name.empty()) {
        why = "a group needs a name";
        return false;
    }
    for (std::size_t g = 0; g < groups.size(); ++g) {
        if (static_cast<int>(g) != group && groups[g].name == name) {
            why = "another group is already named \"" + name + "\"";
            return false;
        }
    }
    SetGroup op = as_set(groups[static_cast<std::size_t>(group)]);
    if (op.name == name) return true;
    op.name = name;
    return submit(op, why);
}

bool EditController::remove_group(int group, std::string& why) {
    const auto& groups = snapshot().edit->groups;
    if (no_group(group, groups.size(), why)) return false;
    return submit(RemoveGroup{groups[static_cast<std::size_t>(group)].id}, why);
}

bool EditController::colour_group(int group, int colour, std::string& why) {
    const auto& groups = snapshot().edit->groups;
    if (no_group(group, groups.size(), why)) return false;
    if (colour < 0 || colour >= static_cast<int>(kColours)) {
        why = "there is no colour " + std::to_string(colour + 1) + " in the palette";
        return false;
    }
    std::vector<Member> members;
    for (const int i : group_members(group)) {
        if (track(i)->colour == colour) continue;
        members.push_back(SetTrackColour{track(i)->id, static_cast<std::uint8_t>(colour)});
    }
    for (const int b : group_bus_members(group)) {
        const Bus& bus = snapshot().edit->buses[static_cast<std::size_t>(b)];
        if (bus.colour == colour) continue;
        members.push_back(SetBusColour{bus.id, static_cast<std::uint8_t>(colour)});
    }
    if (members.empty()) return true;
    return submit_compound(std::move(members), "Group Colour", "recoloured", why);
}

bool EditController::route_group(int group, bool as_return, std::string& why) {
    const auto& groups = snapshot().edit->groups;
    if (no_group(group, groups.size(), why)) return false;
    const std::string gname = groups[static_cast<std::size_t>(group)].name;
    std::vector<AddSend> sends;
    std::vector<SetOutput> outputs;
    for (const int i : group_members(group)) {
        const TrackEdit& t = *track(i);
        if (t.kind == TrackKind::Midi) {
            why = "\"" + t.name + "\" in group \"" + gname +
                  "\" is a MIDI track and has no audio to feed a bus. Nothing was routed.";
            return false;
        }
        if (as_return) {
            outputs.push_back(SetOutput{t.id, kMasterOutput});
            continue;
        }
        const int slot = free_send_slot(t);
        if (slot < 0) {
            why = "\"" + t.name + "\" in group \"" + gname +
                  "\" has no free send slot (A to J are all used). Nothing was routed.";
            return false;
        }
        AddSend s;
        s.strip = t.id;
        s.slot = static_cast<std::uint8_t>(slot);
        sends.push_back(s);
    }
    AddBus bus;
    bus.name = free_bus_name(*snapshot().edit);
    bus.bus = document().reserve_id();
    std::vector<Member> members{bus};
    for (AddSend& s : sends) {
        s.send = document().reserve_id();
        s.bus = bus.bus;
        members.push_back(s);
    }
    for (SetOutput& o : outputs) {
        o.output = bus.bus;
        members.push_back(o);
    }
    return submit_compound(std::move(members), as_return ? "Group Submix" : "Group Send", "routed",
                           why);
}

}  // namespace sonora::ui
