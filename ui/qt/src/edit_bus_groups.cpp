// SPDX-License-Identifier: GPL-3.0-or-later
//
// Aux buses in mix groups, and their colours, on the Edit controller: a
// guitar group holds the guitar tracks and the guitar buses. Each change is
// one undo step, and a refusal names what stood in the way.
#include <algorithm>

#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

std::vector<int> EditController::group_bus_members(int group) const {
    std::vector<int> out;
    const EditState& e = *snapshot().edit;
    if (group < 0 || group >= static_cast<int>(e.groups.size())) return out;
    const auto& m = e.groups[static_cast<std::size_t>(group)].members;
    for (std::size_t b = 0; b < e.buses.size(); ++b) {
        if (std::find(m.begin(), m.end(), e.buses[b].id) != m.end()) {
            out.push_back(static_cast<int>(b));
        }
    }
    return out;
}

std::vector<int> EditController::groups_of_bus(int bus) const {
    std::vector<int> out;
    const EditState& e = *snapshot().edit;
    if (bus < 0 || bus >= static_cast<int>(e.buses.size())) return out;
    const Id id = e.buses[static_cast<std::size_t>(bus)].id;
    for (std::size_t g = 0; g < e.groups.size(); ++g) {
        const auto& m = e.groups[g].members;
        if (std::find(m.begin(), m.end(), id) != m.end()) out.push_back(static_cast<int>(g));
    }
    return out;
}

bool EditController::set_bus_in_group(int group, int bus, bool in, std::string& why) {
    const EditState& e = *snapshot().edit;
    if (group < 0 || group >= static_cast<int>(e.groups.size())) {
        why = "there is no group " + std::to_string(group + 1);
        return false;
    }
    if (bus < 0 || bus >= static_cast<int>(e.buses.size())) {
        why = "that bus is gone";
        return false;
    }
    const Group& g = e.groups[static_cast<std::size_t>(group)];
    const Id id = e.buses[static_cast<std::size_t>(bus)].id;
    SetGroup op{g.id, g.name, g.members, g.attrs, g.relative, g.active};
    const auto at = std::find(op.members.begin(), op.members.end(), id);
    if (in == (at != op.members.end())) return true;
    if (in) {
        op.members.push_back(id);
    } else {
        op.members.erase(at);
    }
    if (op.members.size() < 2) {
        why = "a group needs two or more tracks or buses; dissolve \"" + op.name + "\" instead";
        return false;
    }
    return submit(op, why);
}

bool EditController::set_bus_colour(int bus, int colour, std::string& why) {
    const EditState& e = *snapshot().edit;
    if (bus < 0 || bus >= static_cast<int>(e.buses.size())) {
        why = "that bus is gone";
        return false;
    }
    if (colour < -1 || colour >= static_cast<int>(kColours)) {
        why = "the palette has colours 1 to " + std::to_string(kColours);
        return false;
    }
    const Bus& b = e.buses[static_cast<std::size_t>(bus)];
    const auto stored = colour < 0 ? kNoBusColour : static_cast<std::uint8_t>(colour);
    if (b.colour == stored) return true;
    return submit(SetBusColour{b.id, stored}, why);
}

}  // namespace sonora::ui
