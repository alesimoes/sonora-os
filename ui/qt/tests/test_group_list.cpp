// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pro Tools' Groups list on the Edit controller: on and off, rename (a
// taken name refused), delete and undo, the members' colour, the members
// selected, and a new aux bus fed from the group, by a send on every member
// or by routing every member's output to it, each one undo step, refused
// whole when one member cannot.
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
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

namespace {

constexpr std::uint8_t kMix = model::kGroupVolume | model::kGroupMute;

int list_ops() {
    ModelDocument doc(make_empty_session(5, 48000));
    EditController c(doc);
    std::string why;
    CHECK(c.group_track_list({0, 2}, "Drums", kMix, -1, why));
    CHECK(c.group_track_list({1, 3}, "Vox", kMix, -1, why));
    const auto groups = [&]() -> const std::vector<model::Group>& { return doc.snapshot().edit->groups; };

    CHECK(c.set_group_active(0, false, why) && !groups()[0].active);
    CHECK(c.set_group_active(0, true, why) && groups()[0].active);
    CHECK(!c.rename_group(1, "Drums", why) && why.find("already named") != std::string::npos);
    CHECK(!c.rename_group(1, "  ", why));
    CHECK(c.rename_group(1, " Lead Vox ", why) && groups()[1].name == "Lead Vox");
    CHECK(!c.set_group_active(7, true, why) && why.find("no group 8") != std::string::npos);

    CHECK(c.colour_group(0, 3, why));
    CHECK(doc.snapshot().edit->tracks[0]->colour == 3 && doc.snapshot().edit->tracks[2]->colour == 3);
    CHECK(!c.colour_group(0, 16, why));

    CHECK(c.group_members(1) == std::vector<int>({1, 3}));
    CHECK(c.select_tracks(c.group_members(0)) && c.selected_tracks() == std::vector<int>({0, 2}));

    CHECK(c.remove_group(0, why) && groups().size() == 1);
    CHECK(c.undo(why) && groups().size() == 2 && groups()[0].name == "Drums");
    std::printf("  list ops: ok\n");
    return 0;
}

int routing() {
    ModelDocument doc(make_empty_session(4, 48000));
    EditController c(doc);
    std::string why;
    CHECK(c.group_track_list({0, 1, 3}, "Gtr", kMix, -1, why));

    // Sends: a new bus, and a send from each member's first free slot.
    const auto rev = doc.revision();
    CHECK(c.route_group(0, false, why));
    CHECK(doc.revision() == rev + 1);
    const auto& e = *doc.snapshot().edit;
    CHECK(e.buses.size() == 1 && e.buses[0].name == "Bus 1");
    const model::Id bus = e.buses[0].id;
    for (const int i : {0, 1, 3}) {
        const auto& s = e.tracks[static_cast<std::size_t>(i)]->sends;
        CHECK(s.size() == 1 && s[0].bus == bus && s[0].slot == 0);
    }
    CHECK(e.tracks[2]->sends.empty());

    // A second send goes in slot B; the new bus is Bus 2.
    CHECK(c.route_group(0, false, why));
    CHECK(doc.snapshot().edit->buses[1].name == "Bus 2");
    CHECK(doc.snapshot().edit->tracks[0]->sends[1].slot == 1);

    // Submix: every member's output to a new bus.
    CHECK(c.route_group(0, true, why));
    const auto& e2 = *doc.snapshot().edit;
    const model::Id sub = e2.buses.back().id;
    CHECK(e2.tracks[0]->output == sub && e2.tracks[1]->output == sub && e2.tracks[3]->output == sub);
    CHECK(e2.tracks[2]->output == model::kMasterOutput);
    CHECK(c.undo(why));
    CHECK(doc.snapshot().edit->tracks[0]->output == model::kMasterOutput);
    CHECK(doc.snapshot().edit->buses.size() == 2);

    // A member with every slot used: refused whole, by name; nothing added.
    for (int k = 0; k < 8; ++k) CHECK(c.route_group(0, false, why));
    const auto before = doc.revision();
    CHECK(!c.route_group(0, false, why));
    CHECK(why.find("no free send slot") != std::string::npos && doc.revision() == before);
    std::printf("  routing: ok\n");
    return 0;
}

}  // namespace

int main() {
    if (list_ops() != 0) return 1;
    if (routing() != 0) return 1;
    std::printf("ui group list: all checks passed\n");
    return 0;
}
