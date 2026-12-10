// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's commands through the control server (ADR-0307,
// protocol 106): Hello announces mix.assist and the three commands; propose
// and features carry their text in the Ok reply's message; an apply of the
// proposed members plus a fader is one undo step that the client's single
// Undo takes back, fader included; a stale apply changes nothing.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/mix_assist.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

using namespace sonora;
using namespace sonora::model;
namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

constexpr Id kKick = 100;
constexpr Id kSnare = 200;
constexpr float kKickDb = -4.0f;

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

ReplicationUpdate from_wire(const api::ModelUpdate& m) {
    ReplicationUpdate u;
    u.kind = static_cast<ReplicationUpdate::Kind>(m.kind);
    u.part_count = m.part_count;
    u.part_bytes = m.part_bytes;
    u.revision = m.revision;
    u.undo_floor = m.undo_floor;
    u.next_id = m.next_id;
    u.bytes = m.bytes;
    u.label = m.label;
    return u;
}

constexpr Frames kClipFrames = 9600;
constexpr Id kSourceBase = 1000;

std::string drum_path(Id track) { return "Audio Files/drum_" + std::to_string(track) + ".wav"; }

// A tone of its own on disk for each drum track: the planner leaves a track
// with no audio out of a group, so a track without a clip proves nothing.
void write_drum_audio(const fs::path& session_dir) {
    std::error_code ec;
    fs::create_directories(session_dir / "Audio Files", ec);
    std::vector<float> tone(static_cast<std::size_t>(kClipFrames));
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.25f * std::sin(0.05f * static_cast<float>(i));
    for (const Id id : {kKick, kSnare}) {
        WavWriter w;
        if (!w.open((session_dir / drum_path(id)).string(), 48000, 1,
                    WavWriter::Format::Float32, 0) ||
            !w.write(tone.data(), tone.size()) || !w.close())
            std::fprintf(stderr, "  rig: cannot write the drum file\n");
    }
}

// Two drum tracks the bus planner groups by name, each with a clip of audio.
std::shared_ptr<Snapshot> drum_document() {
    History h(new_session(SessionSettings{}));
    std::string e;
    for (const Id id : {kKick, kSnare}) {
        AddTrack t;
        t.track = id;
        t.playlist = id + 1;
        t.name = id == kKick ? "Kick" : "Snare";
        t.playlist_name = t.name + ".01";
        t.mix.input.push_back(id == kKick ? 0 : 1);
        t.mix.gain_db = id == kKick ? kKickDb : 0.0f;
        if (!h.apply(t, e)) std::fprintf(stderr, "  rig: %s\n", e.c_str());
    }
    // After both tracks: the model hands out ids upward, so a high id used
    // first would make the next track's fixed id "taken".
    for (const Id id : {kKick, kSnare}) {
        AddSource src;
        src.source.id = kSourceBase + id;
        src.source.path = drum_path(id);
        src.source.channels = 1;
        src.source.length = kClipFrames;
        src.source.kind = SourceKind::Recorded;
        src.source.take = static_cast<std::int64_t>(src.source.id);
        src.source.recorded_on_track = id;
        if (!h.apply(src, e)) std::fprintf(stderr, "  rig: %s\n", e.c_str());
        PlaceRegion pr;
        pr.playlist = id + 1;
        pr.region.id = kSourceBase + id + 1;
        pr.region.name = (id == kKick ? "Kick" : "Snare");
        pr.region.length = kClipFrames;
        pr.region.channels.push_back({src.source.id, 0});
        if (!h.apply(pr, e)) std::fprintf(stderr, "  rig: %s\n", e.c_str());
    }
    return std::make_shared<Snapshot>(h.current());
}

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<InProcessEngine> engine;
    api::Inbox in;
    Replica replica;
    std::size_t fed = 0;
    std::shared_ptr<Snapshot> initial;

    explicit Rig(const char* what)
        : dir(fs::temp_directory_path() / (std::string("sonora_test_mix_assist_") + what)) {
        std::error_code ec;
        fs::remove_all(dir, ec);
        SessionConfig cfg;
        cfg.dir = (dir / "session").string();
        cfg.track_count = 4;
        cfg.sample_rate = 48000;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        write_drum_audio(cfg.dir);
        initial = drum_document();
        EngineControlServer::Options opts;
        opts.initial_document = initial;
        engine = std::make_unique<InProcessEngine>(*session, nullptr, opts);
        std::string error;
        CHECK(engine->connect(error));
    }
    ~Rig() {
        engine->shutdown();
        engine.reset();
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    void pump() {
        engine->poll(in);
        for (; fed < in.model.size(); ++fed) {
            std::string err;
            replica.receive(from_wire(in.model[fed]), err);
        }
    }
    // Bounded by polls, not by time: the reply ends the wait.
    const api::CommandReply* await(uint64_t seq) {
        for (int i = 0; i < 20000; ++i) {
            pump();
            for (const api::CommandReply& r : in.replies) {
                if (r.seq == seq) return &r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return nullptr;
    }
    const api::CommandReply* run(const api::CommandRequest& r) { return await(engine->send(r)); }
    const api::CommandReply* undo() { return step(api::ModelAction::Undo); }
    const api::CommandReply* redo() { return step(api::ModelAction::Redo); }
    const api::CommandReply* step(api::ModelAction action) {
        api::ModelRequest m;
        m.action = action;
        return await(engine->submit(m));
    }
    // Applies {kick at `db`} alone, as a plan of faders only.
    const api::CommandReply* apply_kick(float db) {
        SetMix trim{*replica.current().mix.find(kKick)};
        trim.mix.gain_db = db;
        api::MixPlanApply apply;
        apply.base_revision = replica.current().revision;
        std::string bytes, why;
        if (!model::encode_operation(model::Operation{trim}, bytes, why)) return nullptr;
        apply.members = {bytes};
        return run(api::apply_mix_plan_request(apply));
    }
    const api::CommandReply* submit(const model::Operation& op) {
        std::string bytes, why;
        if (!model::encode_operation(op, bytes, why)) return nullptr;
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        m.op = bytes;
        return await(engine->submit(m));
    }
    const api::CommandReply* add_marker() {
        return submit(AddMarker{Marker{replica.current().next_id, 4800, "Verse", 0}});
    }
    bool has_kick() const {
        for (const auto& t : replica.current().edit->tracks) {
            if (t->id == kKick) return true;
        }
        return false;
    }
    std::size_t markers() const { return replica.current().edit->markers->markers.size(); }
    const api::CommandReply* set_kick(float db) {
        SetMix trim{*replica.current().mix.find(kKick)};
        trim.mix.gain_db = db;
        std::string bytes, why;
        if (!model::encode_operation(model::Operation{trim}, bytes, why)) return nullptr;
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        m.op = bytes;
        return await(engine->submit(m));
    }
    bool synced() {
        for (int i = 0; i < 20000 && !replica.synced(); ++i) {
            pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return replica.synced();
    }
    float kick_db() const { return replica.current().mix.find(kKick)->gain_db; }
};

bool ok(const api::CommandReply* r) {
    if (r == nullptr) return false;
    if (r->result != DispatchResult::Ok) std::fprintf(stderr, "  refused: %s\n", r->message.c_str());
    return r->result == DispatchResult::Ok;
}

bool has(const std::vector<std::string>& v, const char* s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

void announces() {
    Rig rig("hello");
    const api::Hello& h = rig.engine->hello();
    CHECK(has(h.capabilities, api::kCapabilityMixAssist));
    CHECK(has(h.implemented_commands, api::kCommandProposeMixPlan));
    CHECK(has(h.implemented_commands, api::kCommandMixFeatures));
    CHECK(has(h.implemented_commands, api::kCommandApplyMixPlan));
    CHECK(h.protocol_version >= 106);
}

void features_in_the_reply() {
    Rig rig("features");
    CHECK(rig.synced());
    const api::CommandReply* r = rig.run(api::mix_features_request());
    CHECK(ok(r));
    if (r == nullptr) return;
    CHECK(mentions(r->message, "\"base_revision\""));
    CHECK(mentions(r->message, "\"Kick\""));
    CHECK(mentions(r->message, "\"measured\": false"));
}

void propose_apply_and_one_undo() {
    Rig rig("apply");
    CHECK(rig.synced());
    const api::CommandReply* r = rig.run(api::propose_mix_plan_request(api::MixPlanScope::Buses));
    CHECK(ok(r));
    if (r == nullptr || r->result != DispatchResult::Ok) return;
    api::MixPlanReply plan;
    std::string why;
    CHECK(api::decode_mix_plan_reply(r->message, plan, why));
    CHECK(plan.base_revision == rig.replica.current().revision);
    CHECK(!plan.steps.empty());

    // The interface's apply: the plan's members and a fader of its own,
    // as a Claude step would add.
    api::MixPlanApply apply;
    apply.base_revision = plan.base_revision;
    for (const api::MixPlanStep& s : plan.steps) {
        apply.members.insert(apply.members.end(), s.members.begin(), s.members.end());
    }
    SetMix trim{*rig.replica.current().mix.find(kKick)};
    trim.mix.gain_db = -10.0f;
    std::string bytes;
    CHECK(model::encode_operation(model::Operation{trim}, bytes, why));
    apply.members.push_back(bytes);

    const std::size_t buses = rig.replica.current().edit->buses.size();
    CHECK(ok(rig.run(api::apply_mix_plan_request(apply))));
    rig.pump();
    CHECK(rig.replica.current().edit->buses.size() == buses + 1);
    CHECK(rig.kick_db() == -10.0f);
    CHECK(rig.replica.history() != nullptr && rig.replica.history()->undo_label() == "Mix Assistant");

    // One Undo: the bus and the routing go, and the fader comes back.
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.replica.current().edit->buses.size() == buses);
    CHECK(*rig.replica.current().edit == *rig.initial->edit);
    CHECK(rig.kick_db() == kKickDb);
}

// ADR-0366: faders alone are still one Edit > Undo step, on the replica the
// interface reads, and Redo sets them again.
void faders_only_apply_is_one_undo_step() {
    Rig rig("faders_only");
    CHECK(rig.synced());
    CHECK(rig.replica.history() != nullptr && !rig.replica.history()->can_undo());
    CHECK(ok(rig.apply_kick(-10.0f)));
    rig.pump();
    CHECK(rig.kick_db() == -10.0f);
    CHECK(rig.replica.history() != nullptr && rig.replica.history()->can_undo() && rig.replica.history()->undo_label() == "Mix Assistant");

    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.kick_db() == kKickDb);
    CHECK(rig.replica.history() != nullptr && !rig.replica.history()->can_undo() && rig.replica.history()->redo_label() == "Mix Assistant");

    CHECK(ok(rig.redo()));
    rig.pump();
    CHECK(rig.kick_db() == -10.0f);
    CHECK(rig.replica.history() != nullptr && rig.replica.history()->can_undo() && !rig.replica.history()->can_redo());

    // Undo once more after the redo: the receipt came back with it.
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.kick_db() == kKickDb);
    CHECK(*rig.replica.current().edit == *rig.initial->edit);
}

// A fader moved by hand after the apply is the user's: Undo and Redo move
// the step alone and never put a value over it.
void hand_moved_fader_is_left_alone() {
    Rig rig("hand_moved");
    CHECK(rig.synced());
    CHECK(ok(rig.apply_kick(-10.0f)));
    rig.pump();
    CHECK(ok(rig.set_kick(-4.0f)));
    rig.pump();
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.kick_db() == -4.0f);
    CHECK(rig.replica.history() != nullptr && !rig.replica.history()->can_undo());

    // Undone, then moved by hand: Redo does not set the plan's -10 again.
    Rig again("hand_moved_redo");
    CHECK(again.synced());
    CHECK(ok(again.apply_kick(-10.0f)));
    CHECK(ok(again.undo()));
    again.pump();
    CHECK(again.kick_db() == kKickDb);
    CHECK(ok(again.set_kick(-4.0f)));
    again.pump();
    CHECK(ok(again.redo()));
    again.pump();
    CHECK(again.kick_db() == -4.0f);
}

// The second Undo is History's own: it takes the older edit and leaves the
// faders where the first one put them.
void second_undo_is_the_older_edit() {
    Rig rig("undo_twice");
    CHECK(rig.synced());
    CHECK(ok(rig.add_marker()));
    CHECK(ok(rig.apply_kick(-10.0f)));
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.kick_db() == kKickDb && rig.markers() == 1);
    CHECK(rig.replica.history() != nullptr &&
          rig.replica.history()->undo_label() != "Mix Assistant");
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.kick_db() == kKickDb && rig.markers() == 0);
    // Redo twice: the marker, then the Mix Assistant with its fader.
    CHECK(ok(rig.redo()));
    CHECK(ok(rig.redo()));
    rig.pump();
    CHECK(rig.kick_db() == -10.0f && rig.markers() == 1);
}

// A new edit after the Undo drops the redo branch, the apply's included.
void new_edit_discards_redo() {
    Rig rig("redo_dropped");
    CHECK(rig.synced());
    CHECK(ok(rig.apply_kick(-10.0f)));
    CHECK(ok(rig.undo()));
    CHECK(ok(rig.add_marker()));
    rig.pump();
    CHECK(rig.replica.history() != nullptr && !rig.replica.history()->can_redo());
    const api::CommandReply* r = rig.redo();
    CHECK(r != nullptr && r->result != DispatchResult::Ok);
    rig.pump();
    CHECK(rig.kick_db() == kKickDb);
}

// The track the plan moved is deleted: the receipt is void, Undo takes the
// deletion back and the next Undo the step alone, never failing on a strip
// that went away.
void track_deleted_after_apply() {
    Rig rig("track_deleted");
    CHECK(rig.synced());
    CHECK(ok(rig.apply_kick(-10.0f)));
    CHECK(ok(rig.submit(RemoveTrack{kKick})));
    rig.pump();
    CHECK(!rig.has_kick());
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.has_kick());
    CHECK(rig.replica.history() != nullptr &&
          rig.replica.history()->undo_label() == "Mix Assistant");
    CHECK(ok(rig.undo()));
    CHECK(ok(rig.redo()));
    rig.pump();
    CHECK(rig.replica.history() != nullptr && rig.replica.history()->can_redo());
    CHECK(ok(rig.redo()));
    rig.pump();
    CHECK(!rig.has_kick());
}

void stale_apply_changes_nothing() {
    Rig rig("stale");
    CHECK(rig.synced());
    const uint64_t revision = rig.replica.current().revision;
    SetMix trim{*rig.replica.current().mix.find(kKick)};
    trim.mix.gain_db = -10.0f;
    api::MixPlanApply apply;
    apply.base_revision = revision + 7;
    std::string bytes, why;
    CHECK(model::encode_operation(model::Operation{trim}, bytes, why));
    apply.members = {bytes};
    const api::CommandReply* r = rig.run(api::apply_mix_plan_request(apply));
    CHECK(r != nullptr && r->result == DispatchResult::Failed);
    CHECK(r != nullptr && r->message == api::kMixPlanStale);
    rig.pump();
    CHECK(rig.replica.current().revision == revision);
    CHECK(rig.kick_db() == kKickDb);
}

}  // namespace

int main() {
    announces();
    features_in_the_reply();
    propose_apply_and_one_undo();
    faders_only_apply_is_one_undo_step();
    hand_moved_fader_is_left_alone();
    second_undo_is_the_older_edit();
    new_edit_discards_redo();
    track_deleted_after_apply();
    stale_apply_changes_nothing();
    if (failures == 0) std::printf("mix_assist_commands: all passed\n");
    return failures == 0 ? 0 : 1;
}
