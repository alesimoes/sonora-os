// SPDX-License-Identifier: GPL-3.0-or-later
//
// Until ADR-0265's engine slice, the real engine's PathOut copies a stereo
// pair over the outputs. So the control server refuses by name a path or
// route that is mono, starts on an odd output or shares an output with the
// Master or another path, and still takes the even-pair exclusive path of
// ADR-0060. Checked through the server as an interface sends it, and case by
// case against the guard.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"
#include "sonora/api/wire.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/path_guard.h"
#include "sonora/session.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

namespace fs = std::filesystem;
namespace model = sonora::model;
using sonora::DispatchResult;

model::ReplicationUpdate from_wire(const sonora::api::ModelUpdate& m) {
    using sonora::api::ModelUpdateKind;
    using Kind = model::ReplicationUpdate::Kind;
    model::ReplicationUpdate u;
    u.kind = m.kind == ModelUpdateKind::Op     ? Kind::Op
             : m.kind == ModelUpdateKind::Undo ? Kind::Undo
             : m.kind == ModelUpdateKind::Redo ? Kind::Redo
                                               : Kind::Snapshot;
    u.revision = m.revision;
    u.undo_floor = m.undo_floor;
    u.next_id = m.next_id;
    u.bytes = m.bytes;
    u.label = m.label;
    return u;
}

bool refused(const model::Snapshot& at, const model::Operation& op) {
    return sonora::path_guard_refusal(at, model::MemberRef(op)) == sonora::kPathGuardRefusal;
}

bool taken(const model::Snapshot& at, const model::Operation& op) {
    return sonora::path_guard_refusal(at, model::MemberRef(op)).empty();
}

int test_each_case() {
    model::History h(model::new_session(model::SessionSettings{}));
    model::AddBus a;
    a.bus = h.current().next_id;
    a.name = "A";
    std::string error;
    CHECK(h.apply(a, error));
    model::AddBus b;
    b.bus = h.current().next_id;
    b.name = "B";
    CHECK(h.apply(b, error));
    const model::Snapshot& s = h.current();
    // The Master plays on outputs 1-2 (0 and 1).
    CHECK(refused(s, model::SetBusPath{a.bus, "A", 4, 1}));
    CHECK(refused(s, model::SetBusPath{a.bus, "A", 3, 2}));
    CHECK(refused(s, model::SetBusPath{a.bus, "A", 0, 2}));
    CHECK(taken(s, model::SetBusPath{a.bus, "A", 4, 2}));
    CHECK(taken(s, model::SetBusPath{a.bus, "A", model::kNoHardwareOut, 2}));
    CHECK(h.apply(model::SetBusPath{a.bus, "A", 4, 2}, error));
    const model::Snapshot& with = h.current();
    CHECK(refused(with, model::SetBusPath{b.bus, "B", 4, 2}));
    CHECK(taken(with, model::SetBusPath{a.bus, "Renamed", 4, 2}));
    CHECK(taken(with, model::SetBusPath{b.bus, "B", 6, 2}));
    CHECK(refused(with, model::RouteToHardware{b.bus, 7, 1}));
    CHECK(refused(with, model::RouteToHardware{b.bus, 5, 2}));
    CHECK(refused(with, model::RouteToHardware{b.bus, 0, 2}));
    CHECK(taken(with, model::RouteToHardware{b.bus, 4, 2}));   // reuses A
    CHECK(taken(with, model::RouteToHardware{b.bus, 8, 2}));
    CHECK(taken(with, model::RouteToHardware{b.bus, model::kNoHardwareOut, 2}));
    model::SetMonitorBus onto;
    onto.bus = with.mix.bus;
    onto.bus.outputs = {{4, 5}};
    CHECK(refused(with, onto));
    return 0;
}

sonora::SessionConfig config(const fs::path& dir) {
    sonora::SessionConfig cfg;
    cfg.dir = dir.string();
    cfg.track_count = 2;
    cfg.sample_rate = 48000;
    cfg.ring_seconds = 0.5;
    cfg.playback.chunk_frames = 4096;
    cfg.playback.window_seconds = 0.1;
    cfg.playback.max_block_frames = 256;
    return cfg;
}

int test_through_the_server() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_path_guard";
    fs::remove_all(dir);
    int failed = 0;
    {
        sonora::Session s(config(dir));
        CHECK(s.create_dirs());
        sonora::FakeBackend::Config fc;
        fc.quantum = 128;
        sonora::FakeBackend audio(fc);
        std::string error;
        CHECK(audio.open({"sonora", 2, 8, 48000, ""}, s, error));
        CHECK(audio.activate(error));
        s.disk().start();
        s.reader().start();
        sonora::InProcessEngine engine(s, &audio);
        CHECK(engine.connect(error));
        sonora::api::Inbox inbox;
        model::Replica replica;
        std::size_t fed = 0;
        // Bounded by progress: five seconds of polls at most.
        const auto feed_until = [&](const auto& done) {
            for (int i = 0; i < 2500; ++i) {
                engine.poll(inbox);
                for (; fed < inbox.model.size(); ++fed) {
                    std::string why;
                    if (!replica.receive(from_wire(inbox.model[fed]), why)) return false;
                }
                if (done()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            return false;
        };
        const auto submit = [&](const model::Operation& op, sonora::api::CommandReply& out) {
            sonora::api::ModelRequest m;
            m.action = sonora::api::ModelAction::Apply;
            std::string why;
            if (!model::encode_operation(op, m.op, why)) return false;
            const uint64_t seq = engine.submit(m);
            return feed_until([&]() {
                for (const auto& r : inbox.replies) {
                    if (r.seq == seq) {
                        out = r;
                        return true;
                    }
                }
                return false;
            });
        };
        CHECK(feed_until([&]() { return replica.synced(); }));
        const model::Id track = replica.current().edit->tracks[0]->id;
        sonora::api::CommandReply r;
        model::AddBus bus;
        bus.bus = replica.current().next_id;
        bus.name = "Cue";
        CHECK(submit(bus, r) && r.result == DispatchResult::Ok);

        for (const model::Operation& op :
             {model::Operation(model::SetBusPath{bus.bus, "Cue", 6, 1}),
              model::Operation(model::SetBusPath{bus.bus, "Cue", 3, 2}),
              model::Operation(model::SetBusPath{bus.bus, "Cue", 0, 2}),
              model::Operation(model::RouteToHardware{track, 7, 1}),
              model::Operation(model::RouteToHardware{track, 5, 2})}) {
            CHECK(submit(op, r));
            CHECK(r.result != DispatchResult::Ok);
            CHECK(r.message.find(sonora::kPathGuardRefusal) != std::string::npos);
        }
        CHECK(submit(model::SetBusPath{bus.bus, "Cue", 2, 2}, r));
        CHECK(r.result == DispatchResult::Ok);
        CHECK(submit(model::RouteToHardware{track, 2, 2}, r));
        CHECK(r.result == DispatchResult::Ok);
        CHECK(feed_until([&]() {
            const auto& t = replica.current().edit->tracks[0];
            return t->output == bus.bus;
        }));

        // A format 30 file the model opens but this sink cannot play is
        // refused whole, naming the bus, and the session stays as it was.
        struct Path {
            std::uint16_t first;
            std::uint8_t width;
        };
        const auto file_with = [&](std::initializer_list<Path> paths, std::string& text) {
            model::History h(replica.current());
            std::string why;
            int n = 0;
            for (const Path& p : paths) {
                model::AddBus add;
                add.bus = h.current().next_id;
                add.name = "Wedge " + std::to_string(++n);
                if (!h.apply(add, why) ||
                    !h.apply(model::SetBusPath{add.bus, add.name, p.first, p.width}, why)) {
                    std::fprintf(stderr, "  model refused: %s\n", why.c_str());
                    return false;
                }
            }
            if (!model::serialize(h.current(), model::WriteInfo{"test", 1}, text, why)) return false;
            text = sonora::api::wire::encode_load("", text);
            return true;
        };
        const auto load = [&](const std::string& text, sonora::api::CommandReply& out) {
            sonora::api::ModelRequest m;
            m.action = sonora::api::ModelAction::Load;
            m.op = text;
            const uint64_t seq = engine.submit(m);
            return feed_until([&]() {
                for (const auto& rp : inbox.replies) {
                    if (rp.seq == seq) {
                        out = rp;
                        return true;
                    }
                }
                return false;
            });
        };
        const std::size_t buses_before = replica.current().edit->buses.size();
        for (const auto& bad : {std::initializer_list<Path>{{4, 1}, {5, 1}},
                                std::initializer_list<Path>{{1, 1}},
                                std::initializer_list<Path>{{3, 2}},
                                std::initializer_list<Path>{{4, 2}, {4, 2}}}) {
            std::string text;
            CHECK(file_with(bad, text));
            CHECK(load(text, r));
            CHECK(r.result != DispatchResult::Ok);
            CHECK(r.message.find(sonora::kPathGuardRefusal) != std::string::npos);
            CHECK(r.message.find("\"Wedge ") != std::string::npos);
            CHECK(replica.current().edit->buses.size() == buses_before);
        }
        std::string legal;
        CHECK(file_with({{4, 2}, {6, 2}}, legal));
        CHECK(load(legal, r));
        if (r.result != DispatchResult::Ok) std::fprintf(stderr, "  %s\n", r.message.c_str());
        CHECK(r.result == DispatchResult::Ok);
        CHECK(feed_until([&]() { return replica.current().edit->buses.size() == buses_before + 2; }));
        engine.shutdown();
        audio.deactivate();
        engine.server().after_deactivate();
        s.reader().stop();
    }
    fs::remove_all(dir);
    return failed;
}

}  // namespace

int main() {
    int failed = test_each_case();
    failed += test_through_the_server();
    if (failed != 0) {
        std::fprintf(stderr, "path_guard: failed\n");
        return 1;
    }
    std::printf("path_guard: passed\n");
    return 0;
}
