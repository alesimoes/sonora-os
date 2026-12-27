// SPDX-License-Identifier: GPL-3.0-or-later
// The map as the automation lane the plug-in plays, through the real model: one
// undo step, and read back as it was written (ADR-0413 section 2).
#include <cmath>

#include "root_test_support.h"
#include "sonora/ui_root_notes/root_lane.h"

using namespace sonora;
using namespace sonora::ui_root_notes;

namespace {

constexpr const char* kUri = "urn:sonora:native:root";

// The value the engine plays at a frame: linear between points, held outside.
float played(const std::vector<model::AutomationPoint>& p, std::int64_t at) {
    if (p.empty()) return 0.0f;
    float value = p.front().value;
    for (std::size_t i = 0; i < p.size() && p[i].at <= at; ++i) {
        value = p[i].value;
        if (i + 1 < p.size() && p[i + 1].at > at)
            value += (p[i + 1].value - p[i].value) * float(at - p[i].at) / float(p[i + 1].at - p[i].at);
    }
    return value;
}

RootMap riff() {
    RootMap m;
    m.set_found({{0, 1000, 65.4, 1.0}, {1000, 2000, 82.4, 1.0}, {5000, 6000, 98.0, 1.0}, {7000, 8000, 110.0, 1.0}});
    return m;
}

int the_lane_steps_from_note_to_note() {
    RootMap m = riff();
    m.select(3, false);
    m.toggle_mute();
    const auto p = lane_points(m);
    for (std::size_t i = 2; i < p.size(); ++i) CHECK(p[i].at > p[i - 2].at && p[i].at >= p[i - 1].at);   // two at a frame at most
    CHECK(played(p, 0) == 65.4f && played(p, 999) == 65.4f);
    CHECK(played(p, 1000) == 82.4f && played(p, 1999) == 82.4f);
    CHECK(played(p, 2000) == 0.0f && played(p, 3500) == 0.0f && played(p, 4999) == 0.0f);   // no ramp across a hole
    CHECK(played(p, 5000) == 98.0f && played(p, 6000) == 0.0f);
    CHECK(played(p, 7500) == 0.0f);   // a muted note
    CHECK(lane_points(RootMap{}).empty());
    return 0;
}

int one_step_and_back() {
    test::Session s;
    const model::Id guitar = s.track("Guit L");
    const model::Id insert = s.insert(guitar, model::PluginFormat::Lv2, kUri, "AS Root");
    CHECK(guitar != 0 && insert != 0);
    RootSlot slot = read_slot(s.now(), guitar, insert);
    CHECK(slot.problem == RootSlot::Problem::None && slot.points.empty() && slot.automation_plays);
    model::EditAutomation edit;
    std::string why;
    CHECK(make_lane_edit(slot, riff(), edit, why));
    CHECK(s.apply(edit));
    slot = read_slot(s.now(), guitar, insert);
    const std::vector<MapNote> back = lane_notes(slot.points);
    const RootMap first = riff();
    CHECK(back.size() == first.notes().size());
    for (std::size_t i = 0; i < back.size(); ++i) {
        CHECK(back[i].start == first.notes()[i].start && back[i].end == first.notes()[i].end);
        CHECK(std::fabs(back[i].hz - first.notes()[i].hz) < 1e-4);
    }
    // A second Apply replaces the whole lane; an empty map takes it away.
    CHECK(make_lane_edit(slot, RootMap{}, edit, why) && s.apply(edit));
    CHECK(read_slot(s.now(), guitar, insert).points.empty());
    CHECK(s.history.undo());
    CHECK(read_slot(s.now(), guitar, insert).points.size() == slot.points.size());
    return 0;
}

int what_cannot_play_a_map() {
    test::Session s;
    const model::Id guitar = s.track("Guit L");
    const model::Id vst3 = s.insert(guitar, model::PluginFormat::Vst3, "0123456789ABCDEF0123456789ABCDEF", "AS Root");
    CHECK(read_slot(s.now(), guitar, vst3).problem == RootSlot::Problem::NotLv2);
    CHECK(read_slot(s.now(), 9999, vst3).problem == RootSlot::Problem::NotATrack);
    CHECK(read_slot(s.now(), guitar, 0).problem == RootSlot::Problem::NoInsert);
    model::EditAutomation edit;
    std::string why;
    CHECK(!make_lane_edit(read_slot(s.now(), guitar, vst3), riff(), edit, why) && !why.empty());
    model::PluginRef p;
    p.id = "urn:sonora:native:root-mono";
    CHECK(is_root_plugin(p));
    p.id = "urn:sonora:native:sub";
    CHECK(!is_root_plugin(p));
    return 0;
}

int automation_off_is_told() {
    test::Session s;
    const model::Id guitar = s.track("Guit L");
    const model::Id insert = s.insert(guitar, model::PluginFormat::Lv2, kUri, "AS Root");
    model::SetMix mix;
    for (const model::TrackMix& m : s.now().mix.tracks)
        if (m.track == guitar) mix.mix = m;
    mix.mix.automation = model::AutomationMode::Off;
    CHECK(s.apply(mix));
    CHECK(!read_slot(s.now(), guitar, insert).automation_plays);
    return 0;
}

}  // namespace

int main() {
    return the_lane_steps_from_note_to_note() + one_step_and_back() + what_cannot_play_a_map() + automation_off_is_told();
}
