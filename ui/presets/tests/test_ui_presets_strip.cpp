// SPDX-License-Identifier: GPL-3.0-or-later
//
// PresetStrip over the two-tier library on the in-memory file fake: list,
// select, apply, Save as, Delete, greyed entries, factory never written.
#include "sonora/presets/factory_presets.h"
#include "sonora/presets/fake_presets.h"
#include "sonora/presets/preset_library.h"
#include "sonora/ui_presets/preset_strip.h"
#include "sonora/ui_presets/profile_catalog.h"
#include "ui_presets_test_support.h"

using namespace sonora::ui_presets;
using namespace ui_presets_test;
namespace presets = sonora::presets;

namespace {

const presets::PresetDirs kDirs{"/share/sonora/presets", "/cfg/sonora/presets"};

struct Rig {
    presets::FakePresetFiles files;
    ProfilePluginCatalog catalog{sonora::analyze::guitar_profile()};
    presets::PresetLibrary library{kDirs, files, catalog};
    PresetStrip strip{library, presets::Family::Guitar};
    Rig() {
        for (const auto& p : presets::factory_presets(presets::Family::Guitar)) {
            std::string bytes;
            presets::Errors e;
            CHECK(presets::write_preset(p, bytes, e));
            files.files[kDirs.factory + "/guitar/" + presets::preset_file_name(p.family, p.name)] = bytes;
        }
        strip.refresh();
    }
};

void lists_the_factory_presets() {
    Rig r;
    CHECK(r.strip.items().size() == 3);
    for (const auto& it : r.strip.items()) CHECK(it.enabled && !it.user);
}

void select_then_apply_is_one_compound() {
    Rig r;
    Session s;
    FakeResolver res;
    PresetPlan plan;
    CHECK(!r.strip.apply(res, nullptr, s.track, {0, 1, 2, 3}, s.ids(), plan));
    CHECK(r.strip.status() == "Choose a preset first.");
    CHECK(r.strip.select(r.strip.items()[0].id));
    CHECK(r.strip.selected() != nullptr);
    CHECK(r.strip.apply(res, nullptr, s.track, {0, 1, 2, 3}, s.ids(), plan));
    CHECK(plan.compound.ops.size() == 4);
    // A refusal is a held status, not a toast.
    CHECK(!r.strip.apply(res, nullptr, s.track, {0}, s.ids(), plan));
    CHECK(!r.strip.status().empty());
}

void a_broken_file_is_greyed_and_unselectable() {
    Rig r;
    r.files.files[kDirs.factory + "/guitar/" + presets::preset_file_name(presets::Family::Guitar, "Bad One")] = "{}";
    r.strip.refresh();
    CHECK(r.strip.items().size() == 4);
    int greyed = 0;
    std::string bad_id;
    for (const auto& it : r.strip.items())
        if (!it.enabled) { ++greyed; bad_id = it.id; CHECK(!it.reason.empty()); }
    CHECK(greyed == 1);
    CHECK(!r.strip.select(bad_id));
    CHECK(r.strip.selected() == nullptr && !r.strip.status().empty());
}

void save_as_goes_to_the_user_tier_and_can_be_deleted() {
    Rig r;
    CHECK(r.strip.select(r.strip.items()[0].id));
    presets::Preset copy = *r.strip.selected();
    CHECK(r.strip.save_as(copy, "My Tight Variant"));
    CHECK(r.strip.items().size() == 4);
    CHECK(r.strip.selected() != nullptr && r.strip.selected()->provenance.source == presets::Source::User);
    const std::string id = r.strip.selected_id();
    CHECK(id.compare(0, 5, "user/") == 0);
    CHECK(r.strip.remove(id));
    CHECK(r.strip.items().size() == 3 && r.strip.selected() == nullptr);
}

void a_factory_entry_cannot_be_deleted() {
    Rig r;
    CHECK(!r.strip.remove(r.strip.items()[0].id));
    CHECK(!r.strip.status().empty());
    CHECK(r.strip.items().size() == 3);
}

}  // namespace

int main() {
    lists_the_factory_presets();
    select_then_apply_is_one_compound();
    a_broken_file_is_greyed_and_unselectable();
    save_as_goes_to_the_user_tier_and_can_be_deleted();
    a_factory_entry_cannot_be_deleted();
    std::puts("ui_presets strip: ok");
    return 0;
}
