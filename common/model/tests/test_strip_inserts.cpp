// SPDX-License-Identifier: GPL-3.0-or-later
//
// Inserts on an aux return and on the Master (ADR-0244): AddInsert names a
// bus or the Master (kMasterOutput), as EditAutomation does; values,
// bypass, removal and undo work on them as on a track's; a move between a
// stereo track, a bus and the Master is allowed, a mono one, a keyed insert
// or one with plugin lanes is refused; the values outlive an undone
// removal; and the chains survive the undo window and the session file
// (format 27; a 26 file holding them is refused).
#include "model_test.h"
#include "sonora/model/insert_key.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

AddInsert add_insert(Ids& ids, Id strip, std::uint8_t slot) {
    AddInsert op;
    op.track = strip;
    op.insert = ids();
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, "urn:sonora:test:comp", "Comp", "1"};
    op.params = {ParamValue{"ratio", 4.0f}};
    return op;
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

// Lead (stereo), Bass (mono), the aux bus Verb; a comp on Verb in slot 0
// and a limiter on the Master in slot 9.
struct Rig {
    History h{new_session(settings())};
    AddTrack lead, bass;
    AddBus verb;
    AddInsert on_verb, on_master;
};

int build(Rig& r) {
    Ids ids(r.h.current());
    r.lead = add_track(ids, "Lead", 2);
    CHECK_APPLY(r.h, r.lead);
    r.bass = add_track(ids, "Bass", 1);
    CHECK_APPLY(r.h, r.bass);
    r.verb.bus = ids();
    r.verb.name = "Verb";
    CHECK_APPLY(r.h, r.verb);
    r.on_verb = add_insert(ids, r.verb.bus, 0);
    CHECK_APPLY(r.h, r.on_verb);
    r.on_master = add_insert(ids, kMasterOutput, 9);
    CHECK_APPLY(r.h, r.on_master);
    return 0;
}

int test_add_on_a_bus_and_the_master() {
    Rig r;
    if (build(r) != 0) return 1;
    const Snapshot& s = r.h.current();
    CHECK(s.edit->buses[0].inserts.size() == 1 && s.edit->buses[0].inserts[0].id == r.on_verb.insert);
    CHECK(s.edit->master_inserts.size() == 1 && s.edit->master_inserts[0].slot == 9);
    CHECK(s.mix.find_insert(r.on_master.insert) != nullptr);
    CHECK(invariants_hold(s));
    StripInsertAt at;
    CHECK(find_strip_insert(*s.edit, r.on_verb.insert, at) && at.kind == StripKind::Bus);
    CHECK(strip_op_id(*s.edit, at) == r.verb.bus);
    CHECK(find_strip_insert(*s.edit, r.on_master.insert, at) && at.kind == StripKind::Master);
    CHECK(strip_op_id(*s.edit, at) == kMasterOutput);
    const auto strips = insert_chain_strips(*s.edit);
    CHECK(strips.size() == 2 && strips[0]->id == r.verb.bus && strips[1]->id == kMasterChain);
    CHECK(strips[1]->channels == 2 && strips[1]->inserts.size() == 1);

    // Values are mix state on any strip.
    CHECK_APPLY(r.h, (SetInsertBypass{r.on_master.insert, true}));
    CHECK(r.h.current().mix.find_insert(r.on_master.insert)->bypass);
    // Structure is undoable, values are not: undo takes the Master's insert
    // away, the bypass making no step of its own.
    CHECK(r.h.undo());
    CHECK(r.h.current().edit->master_inserts.empty());
    CHECK(r.h.redo());

    Ids ids(r.h.current());
    CHECK(refused(r.h, add_insert(ids, r.verb.bus, 0), "slot A on aux bus"));
    CHECK(refused(r.h, add_insert(ids, kMasterOutput, 9), "slot J on the Master"));
    CHECK(refused(r.h, add_insert(ids, 999, 0), "does not exist, nor an aux bus"));
    return 0;
}

// The interface's numbering, which plug-in editors address strips by:
// tracks, then buses, then the Master.
int test_strip_numbering() {
    Rig r;
    if (build(r) != 0) return 1;
    const EditState& e = *r.h.current().edit;
    CHECK(strip_slot_insert(e, 2, 0) == r.on_verb.insert);   // two tracks, then Verb
    CHECK(strip_slot_insert(e, 3, 9) == r.on_master.insert);
    CHECK(strip_slot_insert(e, 3, 0) == 0 && strip_slot_insert(e, 4, 9) == 0);
    CHECK(strip_slot_insert(e, 0, 0) == 0);
    std::size_t index = 0;
    std::uint8_t slot = 0;
    CHECK(locate_strip_slot(e, r.on_master.insert, index, slot) && index == 3 && slot == 9);
    CHECK(locate_strip_slot(e, r.on_verb.insert, index, slot) && index == 2 && slot == 0);
    CHECK(!locate_strip_slot(e, 424242, index, slot));
    return 0;
}

int test_remove_keeps_values_for_undo() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK_APPLY(r.h, (RemoveInsert{r.on_verb.insert}));
    CHECK(r.h.current().edit->buses[0].inserts.empty());
    CHECK(invariants_hold(r.h.current()));
    CHECK(r.h.undo());
    const InsertMix* m = r.h.current().mix.find_insert(r.on_verb.insert);
    CHECK(m != nullptr && m->params.size() == 1 && m->params[0].value == 4.0f);
    CHECK(refused(r.h, (RemoveInsert{424242}), "is not on any track, aux bus or the Master"));
    return 0;
}

int test_moves() {
    Rig r;
    if (build(r) != 0) return 1;
    // Bus to Master, then Master to the stereo track and back to the bus.
    CHECK_APPLY(r.h, (MoveInsert{r.on_verb.insert, kMasterOutput, 3}));
    CHECK(r.h.current().edit->buses[0].inserts.empty());
    CHECK(r.h.current().edit->master_inserts.size() == 2);
    CHECK(r.h.current().edit->master_inserts[0].id == r.on_verb.insert);
    CHECK_APPLY(r.h, (MoveInsert{r.on_verb.insert, r.lead.track, 0}));
    CHECK(r.h.current().edit->tracks[0]->inserts.size() == 1);
    CHECK_APPLY(r.h, (MoveInsert{r.on_verb.insert, r.verb.bus, 5}));
    CHECK(r.h.current().edit->buses[0].inserts[0].slot == 5);
    CHECK(invariants_hold(r.h.current()));
    // Within the Master's own chain.
    CHECK_APPLY(r.h, (MoveInsert{r.on_master.insert, kMasterOutput, 0}));
    CHECK(r.h.current().edit->master_inserts[0].slot == 0);

    CHECK(refused(r.h, (MoveInsert{r.on_verb.insert, r.bass.track, 0}), "-channel track onto a 1"));
    CHECK(refused(r.h, (MoveInsert{r.on_verb.insert, kMasterOutput, 0}), "slot A on the Master"));

    // A keyed track insert, or one with lanes, stays on a track.
    Ids ids(r.h.current());
    const AddInsert keyed = add_insert(ids, r.lead.track, 1);
    CHECK_APPLY(r.h, keyed);
    CHECK_APPLY(r.h, (SetInsertKey{r.lead.track, keyed.insert, r.verb.bus}));
    CHECK(refused(r.h, (MoveInsert{keyed.insert, r.verb.bus, 1}), "only a track's insert takes"));
    CHECK_APPLY(r.h, (SetInsertKey{r.lead.track, keyed.insert, 0}));
    EditAutomation lane;
    lane.track = r.lead.track;
    lane.param = AutomationParam::Plugin;
    lane.from = 0;
    lane.to = 100;
    lane.points = {AutomationPoint{0, 2.0f}};
    lane.insert = keyed.insert;
    lane.key = "ratio";
    CHECK_APPLY(r.h, lane);
    CHECK(refused(r.h, (MoveInsert{keyed.insert, kMasterOutput, 1}), "has automation lanes"));
    return 0;
}

int test_invariants() {
    Rig r;
    if (build(r) != 0) return 1;
    Snapshot s = r.h.current();
    auto edit = std::make_shared<EditState>(*s.edit);
    edit->buses[0].inserts[0].key_bus = r.verb.bus;
    s.edit = edit;
    std::string error;
    CHECK(!check_invariants(s, error) && mentions(error, "only a track's insert takes a side-chain key"));
    edit->buses[0].inserts[0].key_bus = 0;
    edit->master_inserts.push_back(edit->buses[0].inserts[0]);
    CHECK(!check_invariants(s, error));
    return 0;
}

int test_window_and_file() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK_APPLY(r.h, (SetInsertBypass{r.on_verb.insert, true}));
    std::string error;
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == r.h.current());
    CHECK(window->current().edit->master_inserts.size() == 1);

    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.file_version == kFormatVersion && kFormatVersion >= 27);
    CHECK(same_document(l.snapshot, r.h.current()));
    CHECK(l.snapshot.mix.find_insert(r.on_verb.insert)->bypass);
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    // Version 26 knew no such chain.
    std::string old = file;
    old.replace(old.find("\"sonora_session\": 30"), 20, "\"sonora_session\": 26");
    Loaded nope;
    CHECK(!deserialize(old, nope, le));
    CHECK(mentions(le.text(), "version 26 does not define"));
    // A strip with none writes no key.
    History h{new_session(settings())};
    std::string empty;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, empty, error));
    CHECK(empty.find("\"inserts\"") == std::string::npos);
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
    t(test_add_on_a_bus_and_the_master);
    t(test_strip_numbering);
    t(test_remove_keeps_values_for_undo);
    t(test_moves);
    t(test_invariants);
    t(test_window_and_file);
    if (failed != 0) {
        std::fprintf(stderr, "model_strip_inserts: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_strip_inserts: %d passed\n", run);
    return 0;
}
