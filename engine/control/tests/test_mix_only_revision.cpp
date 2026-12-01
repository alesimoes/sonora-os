// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0296: a revision that changes only the mix writes the atomics and
// builds no plan; one that also changes anything else builds exactly one;
// the audio after a mix-only edit is the audio of a full build of the same
// document; a client that leaves mid-ride gets gain, pan and trim put back;
// "cannot be played" is said once per fault, not once per edit.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "mix_move_rig.h"
#include "sonora/api/wire.h"
#include "sonora/revision_kind.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

namespace model = sonora::model;
using mix_move::Rig;
using mix_move::fs::path;

path temp(const char* name) {
    const path d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

float gain_of(float db) { return std::pow(10.0f, db / 20.0f); }
bool near(float a, float b) { return std::fabs(a - b) < 1e-6f; }

// --- the allow-list -------------------------------------------------------

struct Row {
    std::size_t index;
    bool mix_only;
    bool keeps_plan;
    const char* name;
};

template <typename T>
Row row(const char* name) {
    const model::Operation op{T{}};
    return {op.index(), sonora::mix_only(op), sonora::keeps_plan(op), name};
}

// keeps_plan()'s own three: an insert's values, which no plan holds.
bool insert_value(const char* name) {
    const std::string n = name;
    return n == "SetInsertBypass" || n == "SetInsertParams" || n == "SetInsertState";
}

#define ROW(T, want) std::make_pair(row<model::T>(#T), want)

// Every leaf of Operation, once. A new operation fails the count until it
// gets a row here, and with it a decision on whether a plan reads it.
int test_allow_list_table() {
    const std::vector<std::pair<Row, bool>> rows = {
        ROW(AddSource, false), ROW(SetMonitorBus, false), ROW(SetSettings, false),
        ROW(AddMarker, false), ROW(MoveMarker, false), ROW(RemoveMarker, false),
        ROW(RelinkSource, false), ROW(AddTrack, false), ROW(RemoveTrack, false), ROW(DuplicateTrack, false),
        ROW(SetTrackName, false), ROW(SetTrackColour, false), ROW(ReorderTracks, false),
        ROW(PlaceRegion, false), ROW(RecordTake, false), ROW(RecordLoopTake, false),
        ROW(MoveRegion, false), ROW(TrimRegion, false), ROW(SplitRegion, false),
        ROW(RemoveRegion, false), ROW(ShiftRegions, false),
        ROW(SetFade, false), ROW(SetCrossfade, false), ROW(RemoveCrossfade, false),
        ROW(SetRegionName, false), ROW(SetRegionColour, false), ROW(SetRegionGain, false),
        ROW(SetClipGroup, false), ROW(SetRegionSources, false),
        ROW(AddPlaylist, false), ROW(SetActivePlaylist, false), ROW(DuplicatePlaylist, false),
        ROW(SetPlaylistName, false), ROW(RemovePlaylist, false),
        ROW(SetPlaylistRegions, false),
        ROW(AddInsert, false), ROW(RemoveInsert, false), ROW(MoveInsert, false),
        ROW(SetInsertActive, false), ROW(ReplaceInsert, false), ROW(SetInsertBypass, false),
        ROW(SetInsertParams, false), ROW(SetInsertState, false),
        ROW(SetMix, true), ROW(AddBus, false), ROW(RemoveBus, false), ROW(AddSend, false),
        ROW(RemoveSend, false), ROW(SetSendMix, true), ROW(SetBusMix, true),
        ROW(SetOutput, false), ROW(EditAutomation, false), ROW(SetBusPath, false),
        ROW(SetInsertKey, false), ROW(RouteToHardware, false),
        ROW(SetGroup, false), ROW(RemoveGroup, false), ROW(SetVca, false),
        ROW(RemoveVca, false), ROW(SetVcaMix, true), ROW(SetFolder, false),
        ROW(RemoveFolder, false),
        ROW(AddMidiSource, false), ROW(PlaceMidiRegion, false), ROW(EditMidi, false),
        ROW(SetMidiRouting, false),
        ROW(Compound, false),
    };
    CHECK(rows.size() == model::Operation::kinds);
    std::set<std::size_t> seen;
    for (const auto& [r, want] : rows) {
        seen.insert(r.index);
        if (r.mix_only != want) {
            std::fprintf(stderr, "  %s: mix_only %d, the table says %d\n", r.name, r.mix_only,
                         want);
            return 1;
        }
        if (r.keeps_plan != (want || insert_value(r.name))) {
            std::fprintf(stderr, "  %s: keeps_plan %d, the table says %d\n", r.name, r.keeps_plan,
                         want || insert_value(r.name));
            return 1;
        }
    }
    CHECK(seen.size() == model::Operation::kinds);

    // A compound is mix-only when every member is, and an empty one is not.
    model::Compound c;
    CHECK(!sonora::mix_only(model::Operation{c}));
    c.ops.emplace_back(model::SetMix{});
    c.ops.emplace_back(model::SetSendMix{});
    CHECK(sonora::mix_only(model::Operation{c}));
    c.ops.emplace_back(model::MoveRegion{});
    CHECK(!sonora::mix_only(model::Operation{c}));
    return 0;
}

// --- plan counts, rolling ---------------------------------------------------

bool mix_matches(Rig& rig, std::size_t track, float gain_db, float pan) {
    const sonora::Track& t = *rig.session.tracks()[track];
    return near(t.gain(), gain_of(gain_db)) && near(t.pan(), pan);
}

int test_mix_only_builds_no_plan() {
    Rig rig(temp("sonora_test_mix_only_plans"), 32, 200);
    CHECK(rig.ok);
    CHECK(rig.roll());
    CHECK(rig.sync());
    const uint64_t before = rig.plans();
    for (int i = 0; i < 250; ++i) {
        const float pan = (i % 2 == 0) ? 0.25f : -0.25f;
        const float gain = -0.02f * static_cast<float>(i);
        CHECK(rig.apply(mix_move::set_mix(rig.start, 3, gain, pan)));
        CHECK(rig.sync());
        if (!mix_matches(rig, 3, gain, pan)) {
            std::fprintf(stderr, "  move %d: the atomics are not the document's\n", i);
            return 1;
        }
    }
    const uint64_t built = rig.plans() - before;
    std::printf("250 SetMix on 32x200 rolling: %llu plans built\n",
                static_cast<unsigned long long>(built));
    CHECK(built == 0);
    CHECK(rig.session.transport().state() == sonora::TransportState::Rolling);

    // A send level and the master's own mix are values too: a compound of
    // fader and send ride still builds nothing.
    model::Compound both;
    both.ops.emplace_back(mix_move::set_mix(rig.start, 4, -3.0f, 0.5f));
    both.ops.emplace_back(mix_move::set_mix(rig.start, 5, -4.0f, -0.5f));
    CHECK(rig.apply(model::Operation{both}));
    CHECK(rig.sync());
    CHECK(rig.plans() == before);
    CHECK(mix_matches(rig, 4, -3.0f, 0.5f) && mix_matches(rig, 5, -4.0f, -0.5f));

    // Mixed: one plan, and the mix lands too.
    const model::TrackEdit& t0 = *rig.start.edit->tracks[0];
    const model::Playlist* pl = nullptr;
    for (const auto& p : t0.playlists) {
        if (p->id == t0.active_playlist) pl = p.get();
    }
    CHECK(pl != nullptr && !pl->regions.empty());
    model::MoveRegion move;
    move.playlist = pl->id;
    move.region = pl->regions.back().id;
    move.position = pl->regions.back().position + 10 * mix_move::kRegionFrames;
    move.split_right_id = rig.start.next_id;
    model::Compound mixed;
    mixed.ops.emplace_back(mix_move::set_mix(rig.start, 6, -5.0f, 0.75f));
    mixed.ops.emplace_back(move);
    CHECK(rig.apply(model::Operation{mixed}));
    CHECK(rig.sync());
    std::printf("mixed revision: %llu plans built\n",
                static_cast<unsigned long long>(rig.plans() - before));
    CHECK(rig.plans() == before + 1);
    CHECK(mix_matches(rig, 6, -5.0f, 0.75f));
    return 0;
}

// --- what is heard ----------------------------------------------------------

struct Heard {
    uint64_t from = 0;   // the timeline frame of left[0]
    std::vector<float> left, right;
};

int render(Rig& rig, Heard& out) {
    CHECK(rig.audio.run_blocks(4) == 4);
    rig.drain(0);
    rig.drain(1);
    CHECK(rig.roll());
    rig.drain(0);
    rig.drain(1);
    out.from = rig.session.transport().playhead();
    for (int b = 0; b < 128; ++b) {
        if (b % 8 == 0) CHECK(rig.reader_turn());
        CHECK(rig.audio.run_blocks(1) == 1);
    }
    rig.drain(0, &out.left);
    rig.drain(1, &out.right);
    CHECK(out.left.size() == out.right.size() && !out.left.empty());
    CHECK(rig.session.playback_misses() == 0);
    return 0;
}

int test_heard_as_a_full_build() {
    // The same two values, put in the document the server starts from.
    const auto edit = [](model::Snapshot& s) {
        for (model::TrackMix& m : s.mix.tracks) {
            if (m.track == s.edit->tracks[0]->id) {
                m.gain_db = -6.0f;
                m.pan = 0.5f;
            } else if (m.track == s.edit->tracks[1]->id) {
                m.gain_db = -12.0f;
                m.pan = -0.75f;
            }
        }
    };
    Heard edited, built;
    {
        Rig rig(temp("sonora_test_mix_only_heard_a"), 2, 200);
        CHECK(rig.ok);
        CHECK(rig.sync());
        const uint64_t before = rig.plans();
        CHECK(rig.apply(mix_move::set_mix(rig.start, 0, -6.0f, 0.5f)));
        CHECK(rig.apply(mix_move::set_mix(rig.start, 1, -12.0f, -0.75f)));
        CHECK(rig.sync());
        CHECK(rig.plans() == before);
        CHECK(render(rig, edited) == 0);
    }
    {
        Rig rig(temp("sonora_test_mix_only_heard_b"), 2, 200, edit);
        CHECK(rig.ok);
        CHECK(rig.sync());
        CHECK(render(rig, built) == 0);
    }
    const uint64_t from = std::max(edited.from, built.from);
    const uint64_t to = std::min(edited.from + edited.left.size(), built.from + built.left.size());
    CHECK(to > from + 8192);
    double worst = 0.0, energy = 0.0;
    for (uint64_t t = from; t < to; ++t) {
        const std::size_t a = static_cast<std::size_t>(t - edited.from);
        const std::size_t b = static_cast<std::size_t>(t - built.from);
        worst = std::max(worst, static_cast<double>(std::fabs(edited.left[a] - built.left[b])));
        worst = std::max(worst, static_cast<double>(std::fabs(edited.right[a] - built.right[b])));
        energy += std::fabs(built.left[b]) + std::fabs(built.right[b]);
    }
    std::printf("mix-only edit vs full build: %llu frames compared, worst difference %g\n",
                static_cast<unsigned long long>(to - from), worst);
    CHECK(energy > 1.0);
    CHECK(worst == 0.0);
    return 0;
}

// --- a rider that leaves ----------------------------------------------------

// The server takes one request per client in turn, so the rig's sync is
// answered between a second client's requests, not after them: what that
// client asked for is waited on, a sync at a time, never read after one.
template <typename Pred>
bool eventually(Rig& rig, Pred pred) {
    for (int i = 0; i < 10000; ++i) {
        if (!rig.sync()) return false;
        if (pred()) return true;
    }
    return false;
}

int test_forget_restores_gain_pan_trim() {
    Rig rig(temp("sonora_test_mix_only_forget"), 2, 4);
    CHECK(rig.ok);
    CHECK(rig.sync());
    sonora::EngineControlServer& server = rig.engine->server();
    const auto id = server.attach([](sonora::EngineControlServer::Frame) {}, {});
    const auto send = [&](sonora::api::ParamId param, float value, sonora::api::Gesture g) {
        sonora::api::ParameterChange c;
        c.seq = 1;
        c.track = 0;
        c.param = param;
        c.value = value;
        c.gesture = g;
        std::string bytes;
        sonora::api::wire::encode(c, bytes);
        std::vector<std::string> frames;
        std::string error;
        if (!sonora::api::wire::split_frames(bytes, frames, error)) return false;
        for (std::string& f : frames) server.deliver(id, std::move(f));
        return true;
    };
    using sonora::api::Gesture;
    using sonora::api::ParamId;
    for (ParamId p : {ParamId::Gain, ParamId::Pan, ParamId::VolumeTrim}) {
        CHECK(send(p, p == ParamId::Pan ? 0.0f : 1.0f, Gesture::Touch));
    }
    CHECK(send(ParamId::Gain, 0.25f, Gesture::Move));
    CHECK(send(ParamId::Pan, -0.8f, Gesture::Move));
    CHECK(send(ParamId::VolumeTrim, 2.0f, Gesture::Move));
    const sonora::Track& t = *rig.session.tracks()[0];
    CHECK(eventually(rig, [&] {
        return near(t.gain(), 0.25f) && near(t.pan(), -0.8f) && near(t.trim(), 2.0f);
    }));

    server.detach(id);
    CHECK(eventually(rig, [&] { return near(t.trim(), 1.0f) && t.touched() == 0; }));
    const model::TrackMix& m = *rig.start.mix.find(rig.start.edit->tracks[0]->id);
    std::printf("after the rider left: gain %g (document %g), pan %g (document %g), trim %g\n",
                t.gain(), gain_of(m.gain_db), t.pan(), m.pan, t.trim());
    CHECK(near(t.gain(), gain_of(m.gain_db)));
    CHECK(near(t.pan(), m.pan));
    CHECK(near(t.trim(), 1.0f));
    CHECK(t.touched() == 0);
    return 0;
}

// --- one notice per fault ---------------------------------------------------

std::size_t unplayable(Rig& rig) {
    rig.engine->poll(rig.inbox);
    std::size_t n = 0;
    for (const auto& e : rig.inbox.events) {
        if (e.text.find("cannot be played") != std::string::npos) ++n;
    }
    return n;
}

int test_notice_once_per_fault() {
    // Room for the two sources the rig places and no more.
    Rig rig(temp("sonora_test_mix_only_notice"), 2, 4, [](sonora::model::Snapshot&) {}, 2);
    CHECK(rig.ok);
    CHECK(rig.sync());
    CHECK(unplayable(rig) == 0);
    // A third source: the full source table refuses every plan that names
    // it (a missing file no longer refuses a plan, ADR-0301).
    const model::Id track = rig.start.edit->tracks[1]->id;
    const model::Id playlist = rig.start.edit->tracks[1]->active_playlist;
    model::Id next = rig.start.next_id;
    const auto place_missing = [&](model::Id& region) {
        model::AddSource src;
        src.source.id = next++;
        src.source.path = "Audio Files/missing_" + std::to_string(src.source.id) + ".wav";
        src.source.length = 48000;
        src.source.format = model::AudioFormat::Float32;
        src.source.kind = model::SourceKind::Imported;
        model::PlaceRegion place;
        place.playlist = playlist;
        place.region.id = next++;
        place.region.name = "missing";
        place.region.position = 96000;
        place.region.length = 1000;
        place.region.channels = {model::SourceRef{src.source.id, 0}};
        place.split_right_id = next++;
        region = place.region.id;
        model::Compound c;
        c.ops.emplace_back(src);
        c.ops.emplace_back(place);
        return rig.apply(model::Operation{c});
    };
    model::Id bad = 0;
    CHECK(place_missing(bad));
    for (int i = 0; i < 250; ++i) {
        model::SetTrackName name;
        name.track = track;
        name.name = "take " + std::to_string(i);
        CHECK(rig.apply(model::Operation{name}));
    }
    CHECK(rig.sync());
    std::printf("250 edits on an unplayable session: %zu notices\n", unplayable(rig));
    CHECK(unplayable(rig) == 1);

    // Fixed, then broken again: a second fault, a second notice.
    model::RemoveRegion remove;
    remove.playlist = playlist;
    remove.region = bad;
    CHECK(rig.apply(model::Operation{remove}));
    CHECK(rig.sync());
    CHECK(unplayable(rig) == 1);
    CHECK(place_missing(bad));
    CHECK(rig.sync());
    CHECK(unplayable(rig) == 2);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_allow_list_table();
    failed += test_forget_restores_gain_pan_trim();
    failed += test_notice_once_per_fault();
    failed += test_heard_as_a_full_build();
    failed += test_mix_only_builds_no_plan();
    if (failed != 0) return 1;
    std::printf("mix-only revisions: ok\n");
    return 0;
}
