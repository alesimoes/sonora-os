// SPDX-License-Identifier: GPL-3.0-or-later
//
// track.toggle_mute, track.toggle_solo and track.toggle_input_monitor are
// the interface's: the engine has no handler, so the agent's targeted
// command becomes the SetMix the interface would send (ADR-0348). Built from
// a document and applied with the model, as the engine does.
#include <cstdio>
#include <string>

#include "agent_track_commands.h"
#include "sonora/model/replication.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora;

model::Snapshot with_track(model::TrackKind kind) {
    model::Document d(model::new_session(model::SessionSettings{}));
    model::Id next = d.current().next_id;
    model::AddTrack add;
    add.track = next++;
    add.playlist = next++;
    add.name = "Kick";
    add.playlist_name = "Kick.01";
    add.kind = kind;
    if (kind == model::TrackKind::Audio) add.mix.input = {0};
    else add.channels = 0;   // a MIDI track carries no audio channels
    model::ReplicationUpdate u;
    std::string why;
    if (!d.apply(model::Operation(add), u, why)) std::fprintf(stderr, "setup: %s\n", why.c_str());
    return d.current();
}

bool run(const char* id, int32_t target, model::Snapshot& doc, std::string& why) {
    model::Operation op{model::SetSettings{}};
    if (!agent_track_mix_op(id, target, doc, op, why)) return false;
    model::Document d(doc);
    model::ReplicationUpdate u;
    if (!d.apply(op, u, why)) return false;
    doc = d.current();
    return true;
}

const model::TrackMix& mix(const model::Snapshot& s) {
    return *s.mix.find(s.edit->tracks[0]->id);
}

void toggles_the_named_track() {
    model::Snapshot doc = with_track(model::TrackKind::Audio);
    std::string why;
    CHECK(run("track.toggle_mute", 0, doc, why) && mix(doc).mute);
    CHECK(run("track.toggle_mute", 0, doc, why) && !mix(doc).mute);
    CHECK(run("track.toggle_solo", 0, doc, why) && mix(doc).solo);
    CHECK(run("track.toggle_input_monitor", 0, doc, why) &&
          mix(doc).monitor == model::MonitorMode::Input);
    CHECK(run("track.toggle_input_monitor", 0, doc, why) &&
          mix(doc).monitor == model::MonitorMode::Auto);
}

void refuses_what_it_cannot_name() {
    model::Snapshot doc = with_track(model::TrackKind::Audio);
    std::string why;
    CHECK(!run("track.toggle_mute", -1, doc, why) && why.find("no track") != std::string::npos);
    CHECK(!run("track.toggle_mute", 1, doc, why) && why.find("no track 2") != std::string::npos);
    CHECK(!run("transport.play", 0, doc, why));
    CHECK(!is_agent_track_mix_command("track.arm"));
    model::Snapshot midi = with_track(model::TrackKind::Midi);
    CHECK(midi.edit->tracks.size() == 1);
    if (midi.edit->tracks.empty()) return;
    CHECK(!run("track.toggle_input_monitor", 0, midi, why) &&
          why.find("no audio input") != std::string::npos);
}

}  // namespace

int main() {
    toggles_the_named_track();
    refuses_what_it_cannot_name();
    if (failures == 0) std::printf("agent_track_commands: ok\n");
    return failures == 0 ? 0 : 1;
}
