// SPDX-License-Identifier: GPL-3.0-or-later
//
// Aux buses in groups on the controllers: add and remove, a bus fader moving
// its group and a track moving the bus, the group colour and a bus's own, and
// Edit Group keeping the buses it was not asked about.
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "send_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                                     \
    do {                                                                                \
        if (!(cond)) {                                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            return 1;                                                                   \
        }                                                                               \
    } while (0)

int main() {
    ModelDocument doc(make_empty_session(3, 48000));
    EditController c(doc);
    SendController s(doc);
    std::string why;
    CHECK(s.new_bus(why));
    CHECK(c.group_track_list({0, 1}, "Guitarras",
                             model::kGroupVolume | model::kGroupMute, -1, why));
    CHECK(c.set_bus_in_group(0, 0, true, why));
    CHECK(c.group_bus_members(0) == std::vector<int>({0}));
    CHECK(c.groups_of_bus(0) == std::vector<int>({0}));
    const model::Id bus = doc.snapshot().edit->buses[0].id;
    const auto gain = [&](int t) {
        return doc.snapshot().mix.find(doc.snapshot().edit->tracks[static_cast<std::size_t>(t)]->id)->gain_db;
    };

    CHECK(s.set_bus_gain(0, -6.0f, why));
    CHECK(gain(0) == -6.0f && gain(1) == -6.0f && gain(2) == 0.0f);
    CHECK(c.set_gain(0, -9.0f, why));
    CHECK(doc.snapshot().mix.find_bus(bus)->gain_db == -9.0f && gain(1) == -9.0f);
    CHECK(s.toggle_bus_mute(0, why));
    CHECK(doc.snapshot().mix.find(doc.snapshot().edit->tracks[1]->id)->mute);

    CHECK(c.set_bus_colour(0, 4, why) && s.aux(0).colour == 4);
    CHECK(c.colour_group(0, 7, why) && s.aux(0).colour == 7);
    CHECK(c.set_bus_colour(0, -1, why) && s.aux(0).colour == -1);
    CHECK(!c.set_bus_colour(0, 16, why));

    CHECK(c.edit_group(0, "", {0, 1, 2}, why));
    CHECK(c.group_bus_members(0) == std::vector<int>({0}));
    const std::vector<int> none;
    CHECK(c.edit_group(0, "", {0, 1}, why, &none));
    CHECK(c.group_bus_members(0).empty());
    CHECK(c.set_bus_in_group(0, 0, true, why));
    CHECK(c.set_bus_in_group(0, 0, false, why));
    CHECK(c.group_bus_members(0).empty());
    return 0;
}
