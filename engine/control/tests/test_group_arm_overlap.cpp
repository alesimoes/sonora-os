// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0287 §4: a track in two arm-linked groups arms the members of both,
// each once, through the real arm_peer_tracks() the engine control server
// hands install_session_commands(); one hop only; a peer that may not record
// is left alone; disarming takes them all back.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/group_arm.h"
#include "sonora/session.h"
#include "sonora/session_commands.h"

namespace {

namespace fs = std::filesystem;
using sonora::CommandContext;
using sonora::CommandRegistry;
using sonora::DispatchResult;
using namespace model_test;

struct Dir {
    fs::path path;
    explicit Dir(const char* name) : path(fs::temp_directory_path() / name) {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

SetGroup arm_group(Id id, std::vector<Id> members) {
    SetGroup g;
    g.group = id;
    g.name = "G" + std::to_string(id);
    g.members = std::move(members);
    g.attrs = kGroupArm;
    return g;
}

// Six tracks: A = 0 1 2, B = 2 3 4 (track 2 shared, track 4 MIDI), 5 alone.
int test_arm_union() {
    History h{new_session(settings())};
    Ids ids(h.current());
    Id t[6] = {};
    for (int i = 0; i < 6; ++i) {
        AddTrack a = add_track(ids, "T" + std::to_string(i + 1));
        t[i] = a.track;
        CHECK_APPLY(h, a);
    }
    CHECK_APPLY(h, arm_group(h.current().next_id, {t[0], t[1], t[2]}));
    CHECK_APPLY(h, arm_group(h.current().next_id, {t[4], t[3], t[2]}));
    const EditState& e = *h.current().edit;
    CHECK((sonora::arm_peer_tracks(e, 2) == std::vector<std::size_t>{0, 1, 3, 4}));
    CHECK((sonora::arm_peer_tracks(e, 0) == std::vector<std::size_t>{1, 2}));
    CHECK(sonora::arm_peer_tracks(e, 5).empty());
    CHECK(sonora::arm_peer_tracks(e, 6).empty());

    Dir dir("sonora_test_group_arm_overlap");
    sonora::SessionConfig cfg;
    cfg.dir = dir.path.string();
    cfg.track_count = 6;
    cfg.ring_seconds = 0.25;
    sonora::Session s(cfg);
    CHECK(s.create_dirs());
    CommandRegistry reg;
    int take = 1;
    bool quit = false;
    int asked_for_four = 0;
    sonora::install_session_commands(
        reg, s, take, quit, nullptr, nullptr, nullptr,
        [&](std::size_t engine_track, std::string& why) {
            if (engine_track != 4) return true;
            ++asked_for_four;
            why = "a MIDI track; this version records audio only";
            return false;
        },
        nullptr, nullptr,
        [&](std::size_t engine_track) { return sonora::arm_peer_tracks(e, engine_track); });

    CommandContext shared;
    shared.target = 2;
    CHECK(reg.dispatch("track.toggle_arm", shared) == DispatchResult::Ok);
    for (int i : {0, 1, 2, 3}) CHECK(s.tracks()[static_cast<std::size_t>(i)]->rec_armed());
    CHECK(!s.tracks()[4]->rec_armed() && !s.tracks()[5]->rec_armed());
    // Reached through one group only, so asked once.
    CHECK(asked_for_four == 1);
    CHECK(reg.dispatch("track.toggle_arm", shared) == DispatchResult::Ok);
    for (const auto& tr : s.tracks()) CHECK(!tr->rec_armed());

    // One hop: track 0 arms A only, not track 2's other group.
    CommandContext first;
    first.target = 0;
    CHECK(reg.dispatch("track.toggle_arm", first) == DispatchResult::Ok);
    CHECK(s.tracks()[1]->rec_armed() && s.tracks()[2]->rec_armed());
    CHECK(!s.tracks()[3]->rec_armed());
    return 0;
}

// ui.group_override_modifier slice A: argument "alone" arms the pressed track
// only; without it the whole group follows; a suspended group never expands.
int test_arm_alone() {
    History h{new_session(settings())};
    Ids ids(h.current());
    Id t[6] = {};
    for (int i = 0; i < 6; ++i) {
        AddTrack a = add_track(ids, "T" + std::to_string(i + 1));
        t[i] = a.track;
        CHECK_APPLY(h, a);
    }
    CHECK_APPLY(h, arm_group(h.current().next_id, {t[0], t[1], t[2]}));
    SetGroup off = arm_group(h.current().next_id, {t[3], t[4], t[5]});
    off.active = false;
    CHECK_APPLY(h, off);
    const EditState& e = *h.current().edit;

    Dir dir("sonora_test_group_arm_alone");
    sonora::SessionConfig cfg;
    cfg.dir = dir.path.string();
    cfg.track_count = 6;
    cfg.ring_seconds = 0.25;
    sonora::Session s(cfg);
    CHECK(s.create_dirs());
    CommandRegistry reg;
    int take = 1;
    bool quit = false;
    sonora::install_session_commands(
        reg, s, take, quit, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        [&](std::size_t engine_track) { return sonora::arm_peer_tracks(e, engine_track); });

    CommandContext alone;
    alone.target = 1;
    alone.argument = "alone";
    CHECK(reg.dispatch("track.toggle_arm", alone) == DispatchResult::Ok);
    CHECK(s.tracks()[1]->rec_armed());
    CHECK(!s.tracks()[0]->rec_armed() && !s.tracks()[2]->rec_armed());
    CHECK(reg.dispatch("track.toggle_arm", alone) == DispatchResult::Ok);
    for (const auto& tr : s.tracks()) CHECK(!tr->rec_armed());

    CommandContext grouped;
    grouped.target = 1;
    CHECK(reg.dispatch("track.toggle_arm", grouped) == DispatchResult::Ok);
    for (int i : {0, 1, 2}) CHECK(s.tracks()[static_cast<std::size_t>(i)]->rec_armed());
    CHECK(reg.dispatch("track.toggle_arm", grouped) == DispatchResult::Ok);

    CommandContext suspended;
    suspended.target = 4;
    CHECK(reg.dispatch("track.toggle_arm", suspended) == DispatchResult::Ok);
    CHECK(s.tracks()[4]->rec_armed());
    CHECK(!s.tracks()[3]->rec_armed() && !s.tracks()[5]->rec_armed());
    suspended.argument = "alone";
    CHECK(reg.dispatch("track.toggle_arm", suspended) == DispatchResult::Ok);
    for (const auto& tr : s.tracks()) CHECK(!tr->rec_armed());
    return 0;
}

// The stereo members a press passed over, by name; nothing to say otherwise.
int test_stereo_left_unarmed() {
    History h{new_session(settings())};
    Ids ids(h.current());
    AddTrack mono = add_track(ids, "Kick");
    CHECK_APPLY(h, mono);
    AddTrack stereo = add_track(ids, "Overheads");
    stereo.channels = 2;
    stereo.mix.input = {0, 1};
    CHECK_APPLY(h, stereo);
    const EditState& e = *h.current().edit;
    CHECK(sonora::stereo_left_unarmed(e, {}).empty());
    CHECK(sonora::stereo_left_unarmed(e, {0, 7}).empty());
    const std::string said = sonora::stereo_left_unarmed(e, {0, 1});
    CHECK(said.find("\"Overheads\"") != std::string::npos && said.find("Kick") == std::string::npos);
    return 0;
}

}  // namespace

int main() {
    if (test_arm_union() != 0) return 1;
    if (test_arm_alone() != 0) return 1;
    if (test_stereo_left_unarmed() != 0) return 1;
    std::printf("group_arm_overlap: passed\n");
    return 0;
}
