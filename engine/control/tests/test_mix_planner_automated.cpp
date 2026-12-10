// SPDX-License-Identifier: GPL-3.0-or-later
//
// Gain staging on automated tracks: in every mode but Off and Write a Volume lane plays
// in place of the fader, so a SetMix that moves only gain_db would apply and
// never be heard. Such a track is skipped with a note; one without a lane, or
// in Off or Write, is still trimmed. The static mute decides "muted": a Mute
// lane is not played yet (ADR-0027 §9).

#include <string>

#include "mix_planner_rig.h"

using namespace model_test;
using namespace sonora;
using namespace mix_rig;

namespace {

bool noted(const Plan& p, const std::string& subject, const char* what) {
    for (const PlanNote& n : p.notes)
        if (n.subject == subject && mentions(n.text, what)) return true;
    return false;
}

bool moves_fader_of(const Plan& p, Id track) {
    for (const PlanStep& s : p.steps) {
        const auto* m = s.op.get_if<SetMix>();
        if (m != nullptr && m->mix.track == track) return true;
    }
    return false;
}

int set_mode(Rig& r, Id track, AutomationMode mode) {
    SetMix m{*r.h.current().mix.find(track)};
    m.mix.automation = mode;
    CHECK_APPLY(r.h, m);
    return 0;
}

int add_lane(Rig& r, Id track, AutomationParam p, float value) {
    EditAutomation e{track, p, 0, kMaxInteger, {{0, value}, {static_cast<Frames>(kLen), value}}};
    CHECK_APPLY(r.h, e);
    return 0;
}

int propose(Rig& r, Plan& plan, std::string& error, bool& ok) {
    MixAnalysis a;
    CHECK(analyse_session(r.h.current(), r.dir.string(), AnalysisHooks{}, a, error));
    GainStagingPlanner gp(a);
    ok = gp.propose(r.h.current(), plan, error);
    return 0;
}

int test_read_with_volume_lane_is_skipped() {
    Rig r("_auto_read");
    const Id lane = r.add("Lane", tone(440, 0.01));
    const Id plain = r.add("Plain", tone(660, 0.01));
    CHECK(lane != 0 && plain != 0);
    CHECK(r.h.current().mix.find(lane)->automation == AutomationMode::Read);
    if (add_lane(r, lane, AutomationParam::Volume, -6.0f) != 0) return 1;
    Plan plan;
    std::string error;
    bool ok = false;
    if (propose(r, plan, error, ok) != 0) return 1;
    CHECK(ok);
    CHECK(!moves_fader_of(plan, lane));
    CHECK(noted(plan, "Track Lane", "volume automated: not adjusted"));
    CHECK(moves_fader_of(plan, plain));   // the lane-less track is still trimmed

    // Trim plays the volume lane as Read: its gain_db is not heard either.
    if (set_mode(r, lane, AutomationMode::Trim) != 0) return 1;
    if (propose(r, plan, error, ok) != 0) return 1;
    CHECK(ok && !moves_fader_of(plan, lane));
    return 0;
}

int test_every_track_automated_says_why() {
    Rig r("_auto_all");
    const Id t = r.add("Only", tone(440, 0.01));
    CHECK(t != 0);
    if (add_lane(r, t, AutomationParam::Volume, 0.0f) != 0) return 1;
    Plan plan;
    std::string error;
    bool ok = true;
    if (propose(r, plan, error, ok) != 0) return 1;
    CHECK(!ok && mentions(error, "automated volume"));
    return 0;
}

int test_off_and_trim_without_lane_apply() {
    Rig r("_auto_off");
    const Id off = r.add("Off", tone(440, 0.01));
    const Id trim = r.add("Trim", tone(660, 0.01));
    CHECK(off != 0 && trim != 0);
    // Off plays the static fader even over a lane.
    if (add_lane(r, off, AutomationParam::Volume, -6.0f) != 0) return 1;
    if (set_mode(r, off, AutomationMode::Off) != 0) return 1;
    if (set_mode(r, trim, AutomationMode::Trim) != 0) return 1;
    Plan plan;
    std::string error;
    bool ok = false;
    if (propose(r, plan, error, ok) != 0) return 1;
    CHECK(ok && moves_fader_of(plan, off) && moves_fader_of(plan, trim));
    PlanReceipt rc;
    CHECK(accept_plan(r.h, plan, Selection::all(plan), rc, error));
    CHECK(gain_of(r.h.current(), off) > 0.0f);   // -43 LUFS raised toward the target
    return 0;
}

int test_static_mute_decides_over_a_mute_lane() {
    Rig r("_auto_mute");
    const Id muted = r.add("Muted", tone(440, 0.01));
    const Id open = r.add("Open", tone(660, 0.01));
    CHECK(muted != 0 && open != 0);
    // A Mute lane is not played yet (ADR-0027 §9): the static mute is heard.
    SetMix m{*r.h.current().mix.find(muted)};
    m.mix.mute = true;
    CHECK_APPLY(r.h, m);
    if (add_lane(r, muted, AutomationParam::Mute, 0.0f) != 0) return 1;
    if (add_lane(r, open, AutomationParam::Mute, 1.0f) != 0) return 1;
    Plan plan;
    std::string error;
    bool ok = false;
    if (propose(r, plan, error, ok) != 0) return 1;
    CHECK(ok && moves_fader_of(plan, open));
    CHECK(!moves_fader_of(plan, muted) && noted(plan, "Track Muted", "muted"));
    return 0;
}

int test_write_and_off_play_the_fader() {
    Rig r("_auto_write");
    const Id write = r.add("Write", tone(440, 0.01));
    const Id off = r.add("Off", tone(660, 0.01));
    CHECK(write != 0 && off != 0);
    // Write plays the live fader while it writes, even over a volume lane.
    if (add_lane(r, write, AutomationParam::Volume, -6.0f) != 0) return 1;
    if (set_mode(r, write, AutomationMode::Write) != 0) return 1;
    // Off with no lane at all.
    if (set_mode(r, off, AutomationMode::Off) != 0) return 1;
    Plan plan;
    std::string error;
    bool ok = false;
    if (propose(r, plan, error, ok) != 0) return 1;
    CHECK(ok && moves_fader_of(plan, write) && moves_fader_of(plan, off));
    CHECK(!noted(plan, "Track Write", "volume automated"));
    return 0;
}

}  // namespace

int main() {
    if (test_read_with_volume_lane_is_skipped() != 0) return 1;
    if (test_every_track_automated_says_why() != 0) return 1;
    if (test_off_and_trim_without_lane_apply() != 0) return 1;
    if (test_static_mute_decides_over_a_mute_lane() != 0) return 1;
    if (test_write_and_off_play_the_fader() != 0) return 1;
    std::puts("test_mix_planner_automated OK");
    return 0;
}
