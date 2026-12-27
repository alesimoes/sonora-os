// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 E2b: the region and clip commands the engine stages for the
// agent, on regions named by id or on a range of named tracks.
#include "agent_cmd_rig.h"

using namespace cmd_rig;

namespace {

void names_colours_gain() {
    model::Snapshot s = session(2);
    std::string why;
    const std::string both = "regions=" + rgn(s, 0) + "," + rgn(s, 1);
    CHECK(run(s, "region.rename", both + " name=Take 4", -1, why));
    CHECK(active(s, 0).regions[0].name == "Take 4" && active(s, 1).regions[0].name == "Take 4");
    // The read tools' earlier "reg:" names the same region.
    CHECK(run(s, "region.rename", "regions=reg:" + rgn(s, 0).substr(4) + " name=Take 5", -1, why));
    CHECK(active(s, 0).regions[0].name == "Take 5");
    CHECK(run(s, "region.colour", "regions=" + rgn(s, 0) + " colour=5", -1, why));
    CHECK(active(s, 0).regions[0].colour == 4);
    CHECK(run(s, "region.colour", "regions=" + rgn(s, 0) + " colour=track", -1, why));
    CHECK(active(s, 0).regions[0].colour == model::kTrackColour);
    CHECK(!run(s, "region.rename", "name=x", -1, why) && mentions(why, "regions="));
    CHECK(!run(s, "region.rename", "regions=rgn:99999 name=x", -1, why) && mentions(why, "99999"));

    CHECK(run(s, "clip.gain", "regions=" + rgn(s, 0) + " db=-6", -1, why));
    CHECK(active(s, 0).regions[0].gain_db == -6.0f);
    CHECK(run(s, "clip.gain_up", "regions=" + rgn(s, 0), -1, why));
    CHECK(active(s, 0).regions[0].gain_db == -5.0f);
    CHECK(run(s, "clip.gain_down", "regions=" + rgn(s, 0) + " db=2", -1, why));
    CHECK(active(s, 0).regions[0].gain_db == -7.0f);
    // A range on a track: only inside it, on the gain line (ADR-0363 §5).
    CHECK(run(s, "clip.gain", "tracks=" + trk(s, 1) + " from=48000 to=96000 db=-3", -1, why));
    CHECK(!active(s, 1).regions[0].gain_line.empty());
    CHECK(run(s, "clip.gain_line_clear", "regions=" + rgn(s, 1), -1, why));
    CHECK(active(s, 1).regions[0].gain_line.empty());
    // Nothing to clear is no change, refused rather than staged empty.
    CHECK(!run(s, "clip.gain_line_clear", "regions=" + rgn(s, 1), -1, why) &&
          mentions(why, "nothing"));
}

void groups_and_fades() {
    model::Snapshot s = session(1);
    std::string why;
    CHECK(run(s, "edit.separate_at_selection", "tracks=" + trk(s, 0) + " at=240000", -1, why));
    CHECK(active(s, 0).regions.size() == 2);
    const std::string pair = "regions=" + rgn(s, 0, 0) + "," + rgn(s, 0, 1);
    CHECK(run(s, "clip.group", pair, -1, why));
    CHECK(active(s, 0).regions[0].clip_group == active(s, 0).regions[0].id);
    CHECK(active(s, 0).regions[1].clip_group == active(s, 0).regions[0].id);
    CHECK(!run(s, "clip.group", "regions=" + rgn(s, 0, 0), -1, why) && mentions(why, "two"));
    CHECK(run(s, "clip.ungroup", "regions=" + rgn(s, 0, 1), -1, why));
    CHECK(active(s, 0).regions[0].clip_group == 0 && active(s, 0).regions[1].clip_group == 0);

    CHECK(run(s, "edit.fade_to_start", "tracks=" + trk(s, 0) + " at=4800", -1, why));
    CHECK(active(s, 0).regions[0].fade_in.length == 4800);
    CHECK(run(s, "edit.fade_to_end", "tracks=" + trk(s, 0) + " at=470000", -1, why));
    CHECK(active(s, 0).regions[1].fade_out.length == kRegionLength - 470000);
    CHECK(run(s, "edit.fades_remove", pair, -1, why));
    CHECK(active(s, 0).regions[0].fade_in.length == 0 && active(s, 0).regions[1].fade_out.length == 0);
}

}  // namespace

int main() {
    names_colours_gain();
    groups_and_fades();
    if (failures != 0) return 1;
    std::puts("agent_cmd_regions: ok");
    return 0;
}
