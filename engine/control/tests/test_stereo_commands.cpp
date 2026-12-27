// SPDX-License-Identifier: GPL-3.0-or-later
//
// track.combine_stereo and track.split_mono through the control server
// (ADR-0279, protocol 98): Hello announces the capability and both commands;
// Combine with one id finds the partner by name and with two ids takes them
// as given; the result is one undo step a client's Undo takes back; Split
// gives the two mono tracks; every refusal changes nothing and is a held
// Notice naming the cause.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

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

constexpr Frames kFrames = 48000;
constexpr Id kLeft = 100;
constexpr Id kRight = 200;

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

ReplicationUpdate from_wire(const api::ModelUpdate& m) {
    ReplicationUpdate u;
    // The two enums list the same kinds in the same order.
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

void write_take(const fs::path& file) {
    WavWriter w;
    w.open(file.string(), 48000, 1, WavWriter::Format::Float32, 0);
    const std::vector<float> data(kFrames, 0.25f);
    w.write(data.data(), data.size());
    w.close();
}

// "Keys L" and "Keys R", one clip each over the same span.
std::shared_ptr<Snapshot> pair_document(const fs::path& dir) {
    History h(new_session(SessionSettings{}));
    std::string e;
    for (const Id id : {kLeft, kRight}) {
        AddTrack t;
        t.track = id;
        t.playlist = id + 1;
        t.name = id == kLeft ? "Keys L" : "Keys R";
        t.playlist_name = t.name + ".01";
        t.mix.input.push_back(id == kLeft ? 0 : 1);
        t.mix.pan = id == kLeft ? -1.0f : 1.0f;
        h.apply(t, e);
    }
    Id next = 300;
    for (const Id id : {kLeft, kRight}) {
        const std::string file = "Audio Files/keys_" + std::to_string(id) + ".wav";
        write_take(dir / file);
        AddSource add;
        add.source.id = next++;
        add.source.path = file;
        add.source.channels = 1;
        add.source.length = kFrames;
        add.source.format = AudioFormat::Float32;
        h.apply(add, e);
        PlaceRegion place;
        place.playlist = id + 1;
        place.region.id = next++;
        place.region.name = "keys";
        place.region.length = kFrames;
        place.region.channels.push_back({add.source.id, 0});
        if (!h.apply(place, e)) std::fprintf(stderr, "  rig: %s\n", e.c_str());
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
        : dir(fs::temp_directory_path() / (std::string("sonora_test_stereo_commands_") + what)) {
        std::error_code ec;
        fs::remove_all(dir, ec);
        SessionConfig cfg;
        cfg.dir = (dir / "session").string();
        cfg.track_count = 4;
        cfg.sample_rate = 48000;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        initial = pair_document(cfg.dir);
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
    const api::CommandReply* run(const char* command, const std::string& argument) {
        api::CommandRequest r;
        r.command = command;
        r.argument = argument;
        return await(engine->send(r));
    }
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
    // The newest Notice, after the reply that followed it.
    std::string last_notice() const {
        for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
            if (it->kind == api::EventKind::Notice) return it->text;
        }
        return {};
    }
    const TrackEdit& track(std::size_t i) const { return *replica.current().edit->tracks[i]; }
    std::size_t tracks() const { return replica.current().edit->tracks.size(); }
};

bool ok(const api::CommandReply* r) {
    if (r == nullptr) return false;
    if (r->result != DispatchResult::Ok) std::fprintf(stderr, "  refused: %s\n", r->message.c_str());
    return r->result == DispatchResult::Ok;
}

void announces() {
    Rig rig("hello");
    const auto& caps = rig.engine->hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityStereoCombine) != caps.end());
    const auto& impl = rig.engine->hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), api::kCommandCombineStereo) != impl.end());
    CHECK(std::find(impl.begin(), impl.end(), api::kCommandSplitMono) != impl.end());
    CHECK(rig.engine->hello().protocol_version >= 98);
}

void combine_one_id_then_undo() {
    Rig rig("one_id");
    CHECK(rig.synced());
    CHECK(ok(rig.run(api::kCommandCombineStereo, std::to_string(kRight))));
    rig.pump();
    CHECK(rig.tracks() == 1);
    CHECK(rig.track(0).name == "Keys" && rig.track(0).channels == 2);
    CHECK(rig.replica.can_undo());
    CHECK(ok(rig.undo()));
    rig.pump();
    CHECK(rig.tracks() == 2);
    CHECK(*rig.replica.current().edit == *rig.initial->edit);
}

void combine_two_ids_then_split() {
    Rig rig("two_ids");
    CHECK(rig.synced());
    CHECK(ok(rig.run(api::kCommandCombineStereo,
                     std::to_string(kRight) + " " + std::to_string(kLeft))));
    rig.pump();
    CHECK(rig.tracks() == 1);
    const Id stereo = rig.track(0).id;
    CHECK(ok(rig.run(api::kCommandSplitMono, std::to_string(stereo))));
    rig.pump();
    CHECK(rig.tracks() == 2);
    CHECK(rig.track(0).name == "Keys L" && rig.track(1).name == "Keys R");
    CHECK(rig.track(0).channels == 1 && rig.track(1).channels == 1);
}

void refusals_are_held_notices() {
    Rig rig("refusals");
    CHECK(rig.synced());
    const uint64_t revision = rig.replica.current().revision;
    const api::CommandReply* r = rig.run(api::kCommandCombineStereo, "999");
    CHECK(r != nullptr && r->result == DispatchResult::Failed);
    CHECK(r != nullptr && mentions(r->message, "changed nothing"));
    CHECK(mentions(rig.last_notice(), "Combine to Stereo changed nothing"));
    r = rig.run(api::kCommandSplitMono, std::to_string(kLeft));
    CHECK(r != nullptr && r->result == DispatchResult::Failed);
    CHECK(mentions(rig.last_notice(), "needs a stereo audio track"));
    r = rig.run(api::kCommandSplitMono, "x");
    CHECK(r != nullptr && r->result == DispatchResult::Failed);
    CHECK(mentions(rig.last_notice(), "not a track id"));
    rig.session->tracks()[0]->set_rec_armed(true);
    r = rig.run(api::kCommandCombineStereo, std::to_string(kLeft));
    CHECK(r != nullptr && r->result == DispatchResult::Failed);
    CHECK(mentions(rig.last_notice(), "record-armed"));
    rig.session->tracks()[0]->set_rec_armed(false);
    rig.pump();
    CHECK(rig.replica.current().revision == revision);
}

// A stereo track does not record in this version: refused with the reason when
// it is the one pressed, named in a held notice when Arm All passed over it.
void a_stereo_track_is_not_armed() {
    Rig rig("arm");
    CHECK(rig.synced());
    const api::CommandReply* r = rig.run(api::kCommandCombineStereo, std::to_string(kLeft));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);

    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    r = rig.await(rig.engine->send(arm));
    CHECK(r != nullptr && r->result == DispatchResult::Failed && mentions(r->message, "stereo track"));
    CHECK(!rig.session->tracks()[0]->rec_armed());

    AddTrack mono;
    mono.track = rig.replica.current().next_id;
    mono.playlist = mono.track + 1;
    mono.name = "Vox";
    mono.playlist_name = "Vox.01";
    mono.mix.input.push_back(0);
    const std::size_t at = rig.replica.current().edit->tracks.size();
    api::ModelRequest add;
    add.action = api::ModelAction::Apply;
    std::string error;
    CHECK(encode_operation(Operation(mono), add.op, error));
    r = rig.await(rig.engine->submit(add));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);

    r = rig.run("track.arm_all", "");
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(rig.session->tracks()[at]->rec_armed() && !rig.session->tracks()[0]->rec_armed());
    CHECK(mentions(rig.last_notice(), "Not armed: \"") && mentions(rig.last_notice(), "Combine to Stereo"));
}

}  // namespace

int main() {
    announces();
    combine_one_id_then_undo();
    combine_two_ids_then_split();
    refusals_are_held_notices();
    a_stereo_track_is_not_armed();
    if (failures == 0) std::printf("stereo_commands: all passed\n");
    return failures == 0 ? 0 : 1;
}
