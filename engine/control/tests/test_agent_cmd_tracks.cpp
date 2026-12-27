// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 E2a: the track, playlist, VCA, folder, group and marker commands
// the engine stages for the agent, built on the staged copy from explicit
// targets, each applying as the interface's own would, and refused by name
// when a target is missing or wrong.
#include "agent_cmd_rig.h"

using namespace cmd_rig;

namespace {

void new_delete_duplicate() {
    model::Snapshot s = session(1);
    std::string why;
    CHECK(run(s, "track.new", "count=2 channels=2 name=Gtr", -1, why));
    CHECK(s.edit->tracks.size() == 3);
    CHECK(track(s, 1).name == "Gtr 1" && track(s, 2).name == "Gtr 2");
    CHECK(track(s, 1).channels == 2 && track(s, 2).playlists.size() == 1);
    CHECK(run(s, "track.new", "name=Bass", -1, why) && track(s, 3).name == "Bass");
    CHECK(!run(s, "track.new", "count=0", -1, why) && mentions(why, api::kAgentPolicy));
    CHECK(!run(s, "track.new", "channels=6", -1, why) && mentions(why, "channels"));

    CHECK(run(s, "track.duplicate", "", 0, why));
    CHECK(s.edit->tracks.size() == 5 && track(s, 1).name == "T1.dup1");
    CHECK(active(s, 1).regions.size() == 1);

    // Several tracks at once, by id; the target alone otherwise.
    const std::string two = "tracks=" + trk(s, 1) + "," + trk(s, 2);
    CHECK(run(s, "track.delete", two, -1, why) && s.edit->tracks.size() == 3);
    CHECK(run(s, "track.delete", "", 2, why) && s.edit->tracks.size() == 2);
    CHECK(!run(s, "track.delete", "", -1, why) && mentions(why, "tracks="));
    CHECK(!run(s, "track.delete", "", 9, why) && mentions(why, "no track 10"));
    CHECK(!run(s, "track.delete", "tracks=trk:99999", -1, why) && mentions(why, "trk:99999"));
}

void order_name_colour_strip() {
    model::Snapshot s = session(3);
    const model::Id first = track(s, 0).id;
    std::string why;
    CHECK(run(s, "track.move_down", "", 0, why) && track(s, 1).id == first);
    CHECK(run(s, "track.move_up", "", 1, why) && track(s, 0).id == first);
    CHECK(!run(s, "track.move_up", "", 0, why) && mentions(why, "first"));
    // The interface's bare argument still works: a name, a palette number.
    CHECK(run(s, "track.rename", "Lead Vox", 0, why) && track(s, 0).name == "Lead Vox");
    CHECK(run(s, "track.colour", "3", 1, why) && track(s, 1).colour == 2);
    CHECK(!run(s, "track.colour", "colour=17", 1, why) && mentions(why, "palette"));
    CHECK(run(s, "track.hpf.toggle", "", 2, why) && s.mix.find(track(s, 2).id)->filters.hp.enabled);
    CHECK(run(s, "track.toggle_record_safe", "", 2, why) && s.mix.find(track(s, 2).id)->record_safe);
    const model::AutomationMode was = s.mix.find(track(s, 2).id)->automation;
    CHECK(run(s, "track.step_automation_mode", "", 2, why) &&
          s.mix.find(track(s, 2).id)->automation != was);
    CHECK(!run(s, "track.rename", "nick=x", 0, why) && mentions(why, "nick"));
}

// ADR-0387: the console strip's trim, phase and filter frequencies.
void strip_values() {
    model::Snapshot s = session(2);
    const model::Id id = track(s, 0).id;
    std::string why;
    CHECK(run(s, "track.trim", "4.5", 0, why) && s.mix.find(id)->input_stage.trim_db == 4.5f);
    CHECK(run(s, "track.polarity.toggle", "", 0, why) && s.mix.find(id)->input_stage.invert);
    CHECK(run(s, "track.trim", "db=-3", 0, why) && s.mix.find(id)->input_stage.trim_db == -3.0f);
    CHECK(s.mix.find(id)->input_stage.invert);
    CHECK(!run(s, "track.trim", "30", 0, why) && mentions(why, "-24 to 24"));
    CHECK(!run(s, "track.trim", "", 0, why) && mentions(why, "db"));
    CHECK(run(s, "track.hpf.set", "120", 0, why));
    CHECK(s.mix.find(id)->filters.hp.enabled && s.mix.find(id)->filters.hp.freq_hz == 120.0f);
    const std::string both = "tracks=" + trk(s, 0) + "," + trk(s, 1);
    CHECK(run(s, "track.lpf.set", both + " hz=9000", -1, why));
    CHECK(s.mix.find(track(s, 1).id)->filters.lp.freq_hz == 9000.0f);
    CHECK(!run(s, "track.lpf.set", "hz=500", 0, why) && mentions(why, "20000"));
}

void playlists() {
    model::Snapshot s = session(1);
    std::string why;
    const model::Id first = track(s, 0).active_playlist;
    CHECK(run(s, "track.playlist_new", "", 0, why));
    CHECK(track(s, 0).playlists.size() == 2 && track(s, 0).active_playlist != first);
    CHECK(active(s, 0).regions.empty());
    CHECK(run(s, "track.playlist_rename", "Empty take", 0, why) && active(s, 0).name == "Empty take");
    CHECK(run(s, "track.playlist_choose", "T1.01", 0, why) && track(s, 0).active_playlist == first);
    CHECK(run(s, "track.playlist_duplicate", "", 0, why) && track(s, 0).playlists.size() == 3);
    CHECK(active(s, 0).regions.size() == 1);
    CHECK(!run(s, "track.playlist_choose", "nope", 0, why) && mentions(why, "nope"));
    std::size_t removed = 0;
    CHECK(run(s, "track.playlist_delete_unused", "", 0, why, &removed) && removed == 2);
    CHECK(track(s, 0).playlists.size() == 1);
}

void vcas_folders_groups_markers() {
    model::Snapshot s = session(3);
    std::string why;
    const std::string all = "tracks=" + trk(s, 0) + "," + trk(s, 1) + "," + trk(s, 2);
    CHECK(run(s, "vca.new", all + " name=Drums", -1, why) && s.edit->vcas.size() == 1);
    CHECK(s.edit->vcas[0].name == "Drums" && s.edit->vcas[0].members.size() == 3);
    CHECK(run(s, "vca.delete", "Drums", -1, why) && s.edit->vcas.empty());
    CHECK(!run(s, "vca.delete", "Drums", -1, why) && mentions(why, "Drums"));

    CHECK(run(s, "folder.new", "tracks=" + trk(s, 0) + "," + trk(s, 1), -1, why));
    CHECK(s.edit->folders.size() == 1 && s.edit->folders[0].members.size() == 2);
    CHECK(!run(s, "folder.dissolve", "", 2, why) && mentions(why, "no folder"));
    CHECK(run(s, "folder.dissolve", "", 1, why) && s.edit->folders.empty());

    CHECK(run(s, "group.new", all + " name=Kit", -1, why) && s.edit->groups.size() == 1);
    CHECK(s.edit->groups[0].attrs != 0 && s.edit->groups[0].active);
    CHECK(run(s, "group.toggle_suspend", "", 0, why) && !s.edit->groups[0].active);
    CHECK(run(s, "group.new", "tracks=" + trk(s, 0) + "," + trk(s, 1), -1, why));
    // In two groups: the one meant must be named.
    CHECK(!run(s, "group.dissolve", "", 0, why) && mentions(why, "several"));
    const std::string kit = "group=grp:" + std::to_string(s.edit->groups[0].id);
    CHECK(run(s, "group.dissolve", kit, 0, why) && s.edit->groups.size() == 1);
    CHECK(!run(s, "group.new", "tracks=" + trk(s, 0), -1, why));   // a group needs two

    CHECK(run(s, "marker.add", "at=48000 name=Chorus", -1, why));
    CHECK(s.edit->markers->markers.size() == 1 && s.edit->markers->markers[0].name == "Chorus");
    CHECK(!run(s, "marker.add", "name=Nowhere", -1, why) && mentions(why, "at"));
}

}  // namespace

int main() {
    new_delete_duplicate();
    order_name_colour_strip();
    strip_values();
    playlists();
    vcas_folders_groups_markers();
    if (failures != 0) return 1;
    std::puts("agent_cmd_tracks: ok");
    return 0;
}
