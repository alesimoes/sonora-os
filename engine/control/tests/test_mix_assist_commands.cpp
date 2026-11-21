// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's commands through the control server (ADR-0307,
// protocol 106): Hello announces mix.assist and the three commands; propose
// and features carry their text in the Ok reply's message; an apply of the
// proposed members plus a fader is one undo step that the client's single
// Undo takes back, fader included; a stale apply changes nothing.
#include <algorithm>
#include <chrono>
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

// Two drum tracks the bus planner groups by name; no audio needed.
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
    const api::CommandReply* undo() {
        api::ModelRequest m;
        m.action = api::ModelAction::Undo;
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
    stale_apply_changes_nothing();
    if (failures == 0) std::printf("mix_assist_commands: all passed\n");
    return failures == 0 ? 0 : 1;
}
