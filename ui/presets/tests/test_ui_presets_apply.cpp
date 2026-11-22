// SPDX-License-Identifier: GPL-3.0-or-later
//
// to_plan: a preset is one undoable Compound of ordinary inserts, refuses
// whole, and degrades a missing neural asset to a warning. Also the shipped
// factory presets against the guitar profile's real parameter ranges, and a
// preset outside them (the test fails without the range check).
#include <set>

#include "sonora/presets/factory_presets.h"
#include "sonora/presets/preset_codec.h"
#include "sonora/presets/preset_validate.h"
#include "sonora/ui_presets/profile_catalog.h"
#include "ui_presets_test_support.h"

using namespace sonora::ui_presets;
using namespace ui_presets_test;
namespace presets = sonora::presets;
namespace model = sonora::model;

namespace {

presets::Preset first_guitar() { return presets::factory_presets(presets::Family::Guitar)[0]; }

void factory_presets_are_valid_against_the_profile() {
    const ProfilePluginCatalog catalog(sonora::analyze::guitar_profile());
    for (const auto& p : presets::factory_presets(presets::Family::Guitar)) {
        presets::Errors e;
        const bool ok = presets::validate(p, catalog, e);
        if (!ok) std::printf("%s: %s\n", p.name.c_str(), presets::describe(e).c_str());
        CHECK(ok);
    }
}

void a_value_outside_the_plugin_range_is_refused() {
    const ProfilePluginCatalog catalog(sonora::analyze::guitar_profile());
    presets::Preset p = first_guitar();
    p.chain[1].params["drive"] = 99.0f;  // saturator drive tops at 36 dB
    presets::Errors e;
    CHECK(!presets::validate(p, catalog, e));
}

void apply_is_one_undo_step() {
    Session s;
    FakeResolver r;
    PresetPlan plan;
    std::string why;
    const auto before = s.inserts();
    const presets::Preset p = first_guitar();
    CHECK(to_plan(p, r, nullptr, s.track, {0, 1, 2, 3, 4}, s.ids(), plan, why));
    CHECK(plan.compound.label == "Preset: Tight Scooped High-Gain");
    CHECK(plan.compound.ops.size() == p.chain.size());
    CHECK(s.h.apply(model::Operation(plan.compound), why));
    CHECK(s.inserts().size() == p.chain.size());
    CHECK(s.inserts()[1].plugin.id == "urn:sonora:native:saturator");
    const model::InsertMix* im = s.h.current().mix.find_insert(s.inserts()[1].id);
    CHECK(im != nullptr);
    bool drive = false;
    for (const auto& q : im->params) drive = drive || (q.key == "drive" && q.value == 28.0f);
    CHECK(drive);
    CHECK(s.h.undo());
    CHECK(s.inserts() == before);
    CHECK(s.h.redo() && s.inserts().size() == p.chain.size());
}

void the_chain_takes_free_slots_in_its_slot_order() {
    Session s;
    FakeResolver r;
    PresetPlan plan;
    std::string why;
    presets::Preset p = first_guitar();
    std::swap(p.chain[0], p.chain[3]);  // out of order on purpose
    CHECK(to_plan(p, r, nullptr, s.track, {5, 6, 7, 8}, s.ids(), plan, why));
    const auto* first = plan.compound.ops[0].get_if<model::AddInsert>();
    CHECK(first != nullptr && first->slot == 5 && first->plugin.id == "urn:sonora:native:eq");
    bool pre = false;  // the slot-0 (pre) eq, not the post eq swapped to the front
    for (const auto& q : first->params) pre = pre || q.key == "bell1_freq";
    CHECK(pre);
}

void it_refuses_whole_and_says_why() {
    Session s;
    FakeResolver r;
    PresetPlan plan;
    std::string why;
    CHECK(!to_plan(first_guitar(), r, nullptr, s.track, {0, 1}, s.ids(), plan, why));
    CHECK(why == "Needs 4 free insert slots; this track has 2.");
    r.missing = "amp";
    CHECK(!to_plan(first_guitar(), r, nullptr, s.track, {0, 1, 2, 3}, s.ids(), plan, why));
    CHECK(why == "The amp plugin is not installed here.");
    r.missing.clear();
    presets::Preset p = first_guitar();
    p.chain[0].params["warp"] = 1.0f;
    CHECK(!to_plan(p, r, nullptr, s.track, {0, 1, 2, 3}, s.ids(), plan, why));
    CHECK(why.find("no parameter 'warp'") != std::string::npos);
    p.chain.clear();
    CHECK(!to_plan(p, r, nullptr, s.track, {0, 1, 2, 3}, s.ids(), plan, why));
    CHECK(s.inserts().empty());  // nothing reached the session
}

void a_missing_neural_asset_warns_and_never_substitutes() {
    Session s;
    FakeResolver r;
    FakeNeuralProbe probe;
    PresetPlan plan;
    std::string why;
    presets::Preset p = first_guitar();
    p.neural = presets::NeuralAsset{std::string(64, 'a'), presets::NeuralRole::Amp, std::nullopt};
    CHECK(to_plan(p, r, &probe, s.track, {0, 1, 2, 3}, s.ids(), plan, why));
    CHECK(plan.warnings.size() == 1 && plan.notes.empty());
    CHECK(plan.compound.ops.size() == p.chain.size());
    probe.have = std::string(64, 'a');
    CHECK(to_plan(p, r, &probe, s.track, {0, 1, 2, 3}, s.ids(), plan, why));
    CHECK(plan.warnings.empty() && plan.notes.size() == 1);
}

}  // namespace

int main() {
    factory_presets_are_valid_against_the_profile();
    a_value_outside_the_plugin_range_is_refused();
    apply_is_one_undo_step();
    the_chain_takes_free_slots_in_its_slot_order();
    it_refuses_whole_and_says_why();
    a_missing_neural_asset_warns_and_never_substitutes();
    std::puts("ui_presets apply: ok");
    return 0;
}
