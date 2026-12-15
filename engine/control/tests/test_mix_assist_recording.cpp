// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.plan.apply while a take records (ADR-0379 §2): refused with "stop the
// take first" and the document left as it was, whatever plan it carries; the
// same apply goes through once the take stops.
#include <cstdio>
#include <string>

#include "mix_move_rig.h"
#include "sonora/api/mix_assist.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

namespace api = sonora::api;
namespace model = sonora::model;
using mix_move::Rig;

const api::CommandReply* command(Rig& rig, const std::string& id, int32_t target = -1) {
    api::CommandRequest c;
    c.command = id;
    c.target = target;
    return rig.await(rig.engine->send(c));
}

// A plan that adds one aux bus, on the document at `revision`.
api::MixPlanApply add_bus_plan(const model::Snapshot& doc) {
    model::AddBus ab;
    ab.bus = doc.next_id;
    ab.name = "Gtr Body";
    api::MixPlanApply a;
    a.base_revision = doc.revision;
    std::string bytes, why;
    if (model::encode_operation(model::Operation{ab}, bytes, why)) a.members.push_back(bytes);
    return a;
}

// The client's copy of the document, fed from every update the rig polled.
struct Client {
    Rig& rig;
    model::Replica replica;
    std::size_t fed = 0;

    const model::Snapshot& doc() {
        rig.engine->poll(rig.inbox);
        for (; fed < rig.inbox.model.size(); ++fed) {
            const api::ModelUpdate& m = rig.inbox.model[fed];
            model::ReplicationUpdate u;
            u.kind = static_cast<model::ReplicationUpdate::Kind>(m.kind);
            u.part_count = m.part_count;
            u.part_bytes = m.part_bytes;
            u.revision = m.revision;
            u.undo_floor = m.undo_floor;
            u.next_id = m.next_id;
            u.bytes = m.bytes;
            u.label = m.label;
            std::string why;
            replica.receive(u, why);
        }
        return replica.current();
    }
    std::size_t buses() { return doc().edit->buses.size(); }
};

int refused_while_recording() {
    const mix_move::fs::path dir = mix_move::fs::temp_directory_path() / "sonora_test_mix_assist_rec";
    mix_move::fs::remove_all(dir);
    Rig rig(dir, 2, 4);
    CHECK(rig.ok);
    CHECK(rig.sync());
    Client client{rig, {}, 0};
    CHECK(client.doc().edit != nullptr);
    CHECK(rig.audio.connect_inputs_in_order() == 2);
    const api::CommandReply* r = command(rig, "track.toggle_arm", 0);
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Ok);
    r = command(rig, "transport.record");
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Ok);
    CHECK(rig.audio.run_blocks(8) == 8);

    const std::size_t before = client.buses();
    const model::Snapshot doc = client.doc();
    r = rig.await(rig.engine->send(api::apply_mix_plan_request(add_bus_plan(doc))));
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Failed);
    CHECK(r->message.find("stop the take first") != std::string::npos);
    CHECK(client.buses() == before);
    CHECK(client.doc().revision == doc.revision);

    r = command(rig, "transport.stop");
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Ok);
    // The take stays in flight until the disk thread has closed its files:
    // the refusal holds until then, and no longer. Bounded by tries.
    for (int i = 0; i < 2000; ++i) {
        CHECK(rig.sync());
        r = rig.await(rig.engine->send(api::apply_mix_plan_request(add_bus_plan(client.doc()))));
        // A closing take is added to the document: the plan was then stale.
        if (r == nullptr || (r->message.find("stop the take first") == std::string::npos &&
                             r->message != api::kMixPlanStale))
            break;
        rig.audio.run_blocks(1);
    }
    CHECK(r != nullptr);
    if (r->result != sonora::DispatchResult::Ok) std::fprintf(stderr, "  %s\n", r->message.c_str());
    CHECK(r->result == sonora::DispatchResult::Ok);
    CHECK(client.buses() == before + 1);
    return 0;
}

}  // namespace

int main() {
    const int failed = refused_while_recording();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
