// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in preset load as one undo step (ADR-0393): the shape that makes a
// step and the ones that do not, undo and redo with their values, several
// loads walked back in order, a value moved by hand left alone, and the step
// surviving the operation codec.
#include "model_test.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/preset_step.h"

using namespace model_test;

namespace {

// History and its preset steps, moved together as the engine moves them.
struct Doc {
    History h{new_session(settings())};
    PresetSteps steps;
    Id insert = 0;
    std::string error;

    bool build() {
        Ids ids(h.current());
        const AddTrack vox = add_track(ids, "Vox");
        AddInsert a;
        a.track = vox.track;
        a.insert = ids();
        a.slot = 0;
        a.plugin = PluginRef{PluginFormat::Lv2, "urn:sonora:native:eq", "AS EQ", "1"};
        insert = a.insert;
        return apply(vox) && apply(a);
    }
    bool apply(const Operation& op) {
        if (!h.apply(op, error)) return false;
        steps.applied(op, h.current().revision);
        return true;
    }
    bool move(bool undo) {
        const auto values = steps.values(h, undo);
        if (!(undo ? h.undo() : h.redo())) return false;
        return !values || h.apply(*values, error);
    }
    float value(const std::string& key) const {
        const InsertMix* m = h.current().mix.find_insert(insert);
        if (m != nullptr)
            for (const ParamValue& p : m->params)
                if (p.key == key) return p.value;
        return -999.0f;
    }
    bool load(const char* name, float from, float to) {
        // What stands before the load is what the document holds, as the
        // interface fills it: 100 only before the first one.
        const float freq = value("freq") < 0.0f ? 100.0f : value("freq");
        return apply(preset_step(insert, name, {{"gain", from}, {"freq", freq}},
                                 {{"gain", to}, {"freq", 200.0f}}));
    }
};

int test_shape() {
    CHECK(is_preset_step(preset_step(7, "Vocal", {{"a", 0.0f}}, {{"a", 1.0f}})));
    CHECK(is_undoable(preset_step(7, "Vocal", {{"a", 0.0f}}, {{"a", 1.0f}})));
    // A gesture is still mix state, labelled or not.
    CHECK(!is_undoable(SetInsertParams{}));
    Compound other = preset_step(7, "Vocal", {}, {});
    other.label = "Vocal";
    CHECK(!is_preset_step(other) && !is_undoable(other));
    Compound two = preset_step(7, "Vocal", {}, {});
    two.ops[1] = Member(SetInsertParams{8, {}});
    CHECK(!is_preset_step(two) && !is_undoable(two));
    Compound one = preset_step(7, "Vocal", {}, {});
    one.ops.pop_back();
    CHECK(!is_preset_step(one) && !is_undoable(one));
    return 0;
}

int test_undo_and_redo() {
    Doc d;
    CHECK(d.build());
    const std::size_t depth = d.h.undo_depth();
    CHECK(d.load("Vocal Clear", 0.0f, 3.0f));
    CHECK(d.h.undo_depth() == depth + 1 && d.h.undo_label() == "Preset: Vocal Clear");
    CHECK(d.value("gain") == 3.0f && d.value("freq") == 200.0f);
    CHECK(d.load("Snare Crack", 3.0f, 6.0f));
    CHECK(d.h.undo_depth() == depth + 2 && d.value("gain") == 6.0f);

    // Walked back one load at a time, and forward again.
    CHECK(d.move(true) && d.value("gain") == 3.0f);
    CHECK(d.move(true) && d.value("gain") == 0.0f && d.value("freq") == 100.0f);
    CHECK(d.h.undo_depth() == depth);
    CHECK(d.move(false) && d.value("gain") == 3.0f);
    CHECK(d.move(false) && d.value("gain") == 6.0f);
    CHECK(!d.h.can_redo());
    CHECK(d.move(true) && d.value("gain") == 3.0f);
    return 0;
}

int test_hand_move_is_left_alone() {
    Doc d;
    CHECK(d.build());
    CHECK(d.load("Vocal Clear", 0.0f, 3.0f));
    CHECK(d.apply(SetInsertParams{d.insert, {{"gain", 4.5f}, {"freq", 200.0f}}}));
    CHECK(d.move(true) && d.value("gain") == 4.5f && d.value("freq") == 200.0f);
    return 0;
}

// The engine's flush reorders the list and adds keys: still ours to undo,
// and what it added stays.
int test_flushed_list_still_undoes() {
    Doc d;
    CHECK(d.build());
    CHECK(d.load("Vocal Clear", 0.0f, 3.0f));
    CHECK(d.apply(SetInsertParams{d.insert, {{"extra", 9.0f}, {"freq", 200.0f}, {"gain", 3.0f}}}));
    CHECK(d.move(true));
    CHECK(d.value("gain") == 0.0f && d.value("freq") == 100.0f && d.value("extra") == 9.0f);
    return 0;
}

int test_codec() {
    std::string bytes, error;
    CHECK(encode_operation(Operation(preset_step(7, "Vocal", {{"a", 0.0f}}, {{"a", 1.0f}})), bytes, error));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* c = get_if<Compound>(&back);
    CHECK(c != nullptr && is_preset_step(*c));
    return 0;
}

}  // namespace

int main() {
    if (test_shape() || test_undo_and_redo() || test_hand_move_is_left_alone() ||
        test_flushed_list_still_undoes() || test_codec())
        return 1;
    std::printf("model preset step: ok\n");
    return 0;
}
