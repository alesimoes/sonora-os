// SPDX-License-Identifier: GPL-3.0-or-later
//
// Direct hardware outputs (ADR-0265): RouteToHardware as one undo step, the
// implicit path it makes, shares and removes, the explicit path it prefers,
// its refusals, and an implicit or mono path through the codec, the undo
// window and the session file (format 30).
#include "model_test.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

const Bus* bus_on(const Snapshot& s, std::uint16_t first, std::uint8_t width) {
    for (const Bus& b : s.edit->buses) {
        if (b.hardware == first && b.hardware_width == width) return &b;
    }
    return nullptr;
}

Id output_of(const Snapshot& s, Id track) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == track) return t->output;
    }
    return 0;
}

bool refused(History& h, const Operation& op, const char* says) {
    const Snapshot before = h.current();
    std::string error;
    if (h.apply(op, error)) {
        std::fprintf(stderr, "  applied, expected \"%s\"\n", says);
        return false;
    }
    return mentions(error, says) && h.current() == before;
}

int test_route_and_undo() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddTrack kick = add_track(ids, "Kick");
    CHECK_APPLY(h, kick);
    const RouteToHardware out8{kick.track, 7, 1};
    CHECK(is_undoable(out8));
    const std::size_t depth = h.undo_depth();
    CHECK_APPLY(h, out8);
    CHECK(h.undo_depth() == depth + 1);
    const Bus* path = bus_on(h.current(), 7, 1);
    CHECK(path != nullptr && path->implicit && path->name == "Out 8");
    CHECK(path != nullptr && output_of(h.current(), kick.track) == path->id);
    CHECK(invariants_hold(h.current()));

    CHECK(h.undo());
    CHECK(h.current().edit->buses.empty());
    CHECK(output_of(h.current(), kick.track) == kMasterOutput);
    CHECK(h.redo());
    CHECK(bus_on(h.current(), 7, 1) != nullptr);

    // An odd stereo start, named by its two outputs; the mono path it
    // leaves goes in the same step.
    CHECK_APPLY(h, (RouteToHardware{kick.track, 1, 2}));
    CHECK(bus_on(h.current(), 7, 1) == nullptr);
    path = bus_on(h.current(), 1, 2);
    CHECK(path != nullptr && path->name == "Out 2-3");
    CHECK_APPLY(h, (RouteToHardware{kick.track, kNoHardwareOut, 2}));
    CHECK(h.current().edit->buses.empty());
    CHECK(output_of(h.current(), kick.track) == kMasterOutput);
    return 0;
}

int test_shared_and_cleanup() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddTrack a = add_track(ids, "A");
    const AddTrack b = add_track(ids, "B");
    const AddTrack c = add_track(ids, "C");
    CHECK_APPLY(h, a);
    CHECK_APPLY(h, b);
    CHECK_APPLY(h, c);
    CHECK_APPLY(h, (RouteToHardware{a.track, 15, 1}));
    CHECK_APPLY(h, (RouteToHardware{b.track, 15, 1}));
    CHECK(h.current().edit->buses.size() == 1);
    const Id shared = h.current().edit->buses[0].id;
    CHECK(output_of(h.current(), b.track) == shared);

    // One user left keeps it; none removes it, after SetOutput too.
    CHECK_APPLY(h, (SetOutput{a.track, kMasterOutput}));
    CHECK(h.current().edit->buses.size() == 1);
    CHECK_APPLY(h, (SetOutput{b.track, kMasterOutput}));
    CHECK(h.current().edit->buses.empty());

    // RemoveTrack takes the path of its last user with it.
    CHECK_APPLY(h, (RouteToHardware{c.track, 19, 1}));
    CHECK_APPLY(h, (RemoveTrack{c.track}));
    CHECK(h.current().edit->buses.empty());
    CHECK(h.undo());
    CHECK(bus_on(h.current(), 19, 1) != nullptr);

    // A send into it keeps it once its strip leaves.
    CHECK_APPLY(h, (RouteToHardware{a.track, 11, 2}));
    const Id path = bus_on(h.current(), 11, 2)->id;
    Ids more(h.current());
    AddSend send;
    send.strip = b.track;
    send.send = more();
    send.bus = path;
    CHECK_APPLY(h, send);
    CHECK_APPLY(h, (SetOutput{a.track, kMasterOutput}));
    CHECK(bus_on(h.current(), 11, 2) != nullptr);
    CHECK_APPLY(h, (RemoveSend{send.send}));
    CHECK_APPLY(h, (RouteToHardware{a.track, 11, 2}));
    CHECK(bus_on(h.current(), 11, 2)->id == path);

    // Named in I/O Setup, it is explicit and stays when unused.
    CHECK_APPLY(h, (SetBusPath{path, "Wedge", 11, 2}));
    CHECK(!bus_on(h.current(), 11, 2)->implicit);
    CHECK_APPLY(h, (SetOutput{a.track, kMasterOutput}));
    CHECK(bus_on(h.current(), 11, 2) != nullptr);
    CHECK(invariants_hold(h.current()));
    return 0;
}

int test_explicit_first_and_refusals() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddTrack a = add_track(ids, "A");
    CHECK_APPLY(h, a);
    AddBus wedge;
    wedge.bus = ids();
    wedge.name = "Wedge";
    CHECK_APPLY(h, wedge);
    CHECK_APPLY(h, (SetBusPath{wedge.bus, "Wedge", 14, 2}));
    // The overlap ADR-0060 refused: a second path on the same pair and one
    // on the Master's.
    AddBus again;
    again.bus = ids();
    again.name = "Again";
    CHECK_APPLY(h, again);
    CHECK_APPLY(h, (SetBusPath{again.bus, "Again", 0, 2}));
    CHECK_APPLY(h, (RouteToHardware{a.track, 14, 2}));
    CHECK(output_of(h.current(), a.track) == wedge.bus);
    CHECK(h.current().edit->buses.size() == 2);

    CHECK(refused(h, RouteToHardware{wedge.bus, 3, 1}, "is an output path"));
    CHECK(refused(h, RouteToHardware{a.track, 3, 3}, "1 or 2 outputs wide"));
    CHECK(refused(h, RouteToHardware{a.track, kMaxOutputChannels - 1, 2}, "outputs 1 to 64"));
    CHECK(refused(h, RouteToHardware{9999, 3, 1}, "neither a track nor an aux bus"));

    // The bus cap is loud: no silent reuse, no partial bus.
    Ids fill(h.current());
    while (h.current().edit->buses.size() < kMaxBuses) {
        AddBus extra;
        extra.bus = fill();
        extra.name = "Fill";
        CHECK_APPLY(h, extra);
    }
    CHECK(refused(h, RouteToHardware{a.track, 30, 1}, "at most 256"));
    return 0;
}

// An aux bus's own Out takes the same chooser as a track's (owner,
// 2026-11-15): mono or stereo, shared with a track, undone in one step.
int test_bus_to_hardware() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddTrack a = add_track(ids, "A");
    CHECK_APPLY(h, a);
    AddBus verb;
    verb.bus = ids();
    verb.name = "Verb";
    CHECK_APPLY(h, verb);
    CHECK_APPLY(h, (RouteToHardware{verb.bus, 19, 1}));
    const Bus* path = bus_on(h.current(), 19, 1);
    CHECK(path != nullptr && path->implicit && path->name == "Out 20");
    const Id mono = path != nullptr ? path->id : 0;
    CHECK(h.current().edit->buses[0].output == mono);
    CHECK(invariants_hold(h.current()));
    CHECK_APPLY(h, (RouteToHardware{a.track, 19, 1}));
    CHECK(output_of(h.current(), a.track) == mono);
    CHECK_APPLY(h, (RouteToHardware{verb.bus, 14, 2}));
    CHECK(bus_on(h.current(), 19, 1) != nullptr);   // the track still uses it
    CHECK(h.current().edit->buses[0].output == bus_on(h.current(), 14, 2)->id);
    CHECK(h.undo());
    CHECK(h.current().edit->buses[0].output == mono);
    CHECK(bus_on(h.current(), 14, 2) == nullptr);
    CHECK_APPLY(h, (RouteToHardware{verb.bus, kNoHardwareOut, 2}));
    CHECK(h.current().edit->buses[0].output == kMasterOutput);
    return 0;
}

int test_codec_window_and_file() {
    std::string bytes;
    std::string error;
    CHECK(encode_operation(RouteToHardware{5, 19, 1}, bytes, error));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* r = back.get_if<RouteToHardware>();
    CHECK(r != nullptr && r->strip == 5 && r->first == 19 && r->width == 1);
    CHECK(std::string(operation_name(back)) == "RouteToHardware");

    Document doc(new_session(settings()), 4096);
    Replica replica;
    ReplicationUpdate u;
    CHECK(doc.snapshot(u, error) && replica.receive(u, error));
    Ids ids(doc.current());
    const AddTrack a = add_track(ids, "A");
    const AddTrack b = add_track(ids, "B");
    CHECK(doc.apply(a, u, error) && replica.receive(u, error));
    CHECK(doc.apply(b, u, error) && replica.receive(u, error));
    CHECK(doc.apply(RouteToHardware{a.track, 7, 1}, u, error) && replica.receive(u, error));
    CHECK(doc.apply(RouteToHardware{b.track, 1, 2}, u, error) && replica.receive(u, error));
    CHECK(replica.current() == doc.current());
    Replica late;
    CHECK(doc.snapshot(u, error) && late.receive(u, error));
    CHECK(late.current() == doc.current());
    CHECK(bus_on(late.current(), 7, 1) != nullptr && bus_on(late.current(), 7, 1)->implicit);

    std::string file;
    CHECK(serialize(doc.current(), WriteInfo{"test", 1}, file, error));
    CHECK(kFormatVersion == 30);
    CHECK(mentions(file, "\"hardware_width\": 1"));
    CHECK(mentions(file, "\"implicit\": true"));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(same_document(l.snapshot, doc.current()));
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error));
    CHECK(again == file);

    // Version 29 defines neither key.
    const std::string version = "\"sonora_session\": 30";
    std::string old = file;
    old.replace(old.find(version), version.size(), "\"sonora_session\": 29");
    Loaded nope;
    CHECK(!deserialize(old, nope, le));
    CHECK(mentions(le.text(), "\"hardware_width\", which version 29 does not define"));
    old.replace(old.find("\"hardware_width\": 1,"), 20, "");
    CHECK(!deserialize(old, nope, le));
    CHECK(mentions(le.text(), "\"implicit\", which version 29 does not define"));

    // An implicit key on a bus that is no path is refused by key path.
    std::string stray = file;
    stray.replace(stray.find("\"hardware\": 1,"), 14, "");
    CHECK(!deserialize(stray, nope, le));
    CHECK(mentions(le.text(), "is only on an output path"));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_route_and_undo);
    t(test_shared_and_cleanup);
    t(test_explicit_first_and_refusals);
    t(test_bus_to_hardware);
    t(test_codec_window_and_file);
    if (failed != 0) {
        std::fprintf(stderr, "model_direct_hw_outputs: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_direct_hw_outputs: %d passed\n", run);
    return 0;
}
