// SPDX-License-Identifier: GPL-3.0-or-later
//
// Volume automation relative to the fader (ADR-0373): the lane is an offset
// in dB on the track's fader. A fader move under a lane shifts the whole
// ride by its dB; an empty lane plays the fader; the first and last points
// hold outside the lane; Off plays the fader alone. A held ride in Touch
// writes the offset it found plus how far the fader moved (no jump when it
// does not move), Trim adds the movement to the lane, Write holds the
// offset from where the pass began. The output is the same however the
// callbacks are cut, so a bounce in fixed blocks nulls against the live
// roll. No allocation in process().
#include "automation_rig.h"

namespace {

using sonora::AutomationWrite;
using sonora::kWriteVolumeAdd;

// A ride whose points all lie in [2000, 6000].
const std::vector<PlanAutoPoint> kInside = {{2000, -6.0f}, {4000, -18.0f}, {6000, -3.0f}};

std::vector<AutomationWrite> drained(Session& s) {
    std::vector<AutomationWrite> got(4096);
    got.resize(s.take_automation_writes(got.data(), got.size()));
    return got;
}

// The gain each frame of the last block applied.
std::vector<float> gains(const Rig& rig, int64_t start, uint32_t n = kBlock) {
    std::vector<float> g(n);
    for (uint32_t i = 0; i < n; ++i) g[i] = rig.out[0][i] / source_value(5, 0, start + i);
    return g;
}

bool all_near(const std::vector<float>& g, float want, const char* what, float tol = 1e-4f) {
    for (std::size_t i = 0; i < g.size(); ++i) {
        if (!near(g[i], want, tol)) {
            std::fprintf(stderr, "  %s: frame %zu applies %.7f, want %.7f\n", what, i,
                         static_cast<double>(g[i]), static_cast<double>(want));
            return false;
        }
    }
    return true;
}

// Rolled from `start` with the fader at `fader_db`, `blocks` callbacks.
std::vector<float> roll(const std::string& name, float fader_db, uint64_t start, int blocks,
                        const std::vector<PlanAutoPoint>& lane = kRide) {
    Rig rig(name);
    std::vector<float> out;
    rig.session->tracks()[0]->set_mix_gain(gain_of_db(fader_db));
    if (!rig.load(lane) || !rig.park(start)) return out;
    rig.session->play();
    for (int b = 0; b < blocks; ++b) {
        rig.block();
        out.insert(out.end(), rig.out[0].begin(), rig.out[0].begin() + kBlock);
    }
    return out;
}

int test_the_fader_shifts_the_whole_ride() {
    reset_heap_counts();
    const std::vector<float> unity = roll("rel_unity", 0.0f, 3500, 30);
    const std::vector<float> down = roll("rel_down", -6.0f, 3500, 30);
    CHECK(unity.size() == down.size() && !unity.empty());
    const float g = gain_of_db(-6.0f);
    for (std::size_t i = 0; i < unity.size(); ++i) {
        if (!near(down[i], unity[i] * g, 1e-4f)) {
            std::fprintf(stderr, "  frame %zu: %.7f, want %.7f\n", 3500 + i,
                         static_cast<double>(down[i]), static_cast<double>(unity[i] * g));
            return 1;
        }
    }
    // At unity the offset is the level: the lane exactly, as before.
    for (std::size_t i = 0; i < unity.size(); ++i) {
        const auto f = static_cast<int64_t>(3500 + i);
        CHECK(near(unity[i], source_value(5, 0, f) * expected_gain(kRide, f)));
    }
    return 0;
}

// Read: a fader moved while the ride plays is heard, ramped over one
// callback as a static fader is, and then plays the lane on the new base.
int test_a_fader_move_under_a_lane_is_heard_in_read() {
    Rig rig("rel_read_move");
    const std::vector<PlanAutoPoint> flat = {{0, -10.0f}};
    CHECK(rig.load(flat));
    CHECK(rig.park(2000));
    Session& s = *rig.session;
    s.play();
    rig.block();
    CHECK(all_near(gains(rig, 2000), gain_of_db(-10.0f), "before the move"));
    reset_heap_counts();
    s.tracks()[0]->set_mix_gain(gain_of_db(-3.0f));
    rig.block();
    const std::vector<float> ramp = gains(rig, 2000 + kBlock);
    CHECK(near(ramp.back(), gain_of_db(-13.0f), 1e-4f));
    CHECK(ramp.front() < gain_of_db(-10.0f) && ramp.front() > gain_of_db(-13.0f));
    rig.block();
    CHECK(all_near(gains(rig, 2000 + 2 * kBlock), gain_of_db(-13.0f), "after the move"));
    CHECK(heap_untouched());
    return 0;
}

int test_an_empty_lane_plays_the_fader() {
    const std::vector<float> out = roll("rel_empty", -6.0f, 3000, 4, {});
    CHECK(!out.empty());
    for (std::size_t i = 0; i < out.size(); ++i) {
        CHECK(near(out[i], source_value(5, 0, static_cast<int64_t>(3000 + i)) * gain_of_db(-6.0f)));
    }
    return 0;
}

int test_the_ends_hold_outside_the_points() {
    const std::vector<float> before = roll("rel_before", -2.0f, 500, 3, kInside);
    const std::vector<float> after = roll("rel_after", -2.0f, 7000, 3, kInside);
    CHECK(!before.empty() && !after.empty());
    for (std::size_t i = 0; i < before.size(); ++i) {
        CHECK(near(before[i], source_value(5, 0, static_cast<int64_t>(500 + i)) * gain_of_db(-8.0f)));
        CHECK(near(after[i], source_value(5, 0, static_cast<int64_t>(7000 + i)) * gain_of_db(-5.0f)));
    }
    return 0;
}

int test_off_plays_the_fader_alone() {
    Rig rig("rel_off");
    Session& s = *rig.session;
    s.tracks()[0]->set_mix_gain(gain_of_db(-6.0f));
    s.tracks()[0]->set_automation(Track::Automation::Off);
    CHECK(rig.load(kRide));
    CHECK(rig.park(3000));
    s.play();
    rig.block();
    CHECK(all_near(gains(rig, 3000), gain_of_db(-6.0f), "off"));
    return 0;
}

// Touch over a flat -10 dB offset on a -6 dB fader: the touch alone holds
// -16 and writes -10; pushed 4 dB it plays -12 and writes -6. The base the
// stored static holds is not moved by the ride.
int test_touch_writes_the_offset_plus_the_move() {
    Rig rig("rel_touch");
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_mix_gain(gain_of_db(-6.0f));
    track.set_automation(Track::Automation::Touch);
    CHECK(rig.load({{0, -10.0f}}));
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    (void)drained(s);
    reset_heap_counts();
    track.set_touched(kAutoVolume, true);
    rig.block();
    CHECK(all_near(gains(rig, 2000 + kBlock), gain_of_db(-16.0f), "touched, not moved"));
    std::vector<AutomationWrite> w = drained(s);
    CHECK(w.size() == 1 && w[0].param == kAutoVolume && near(w[0].value, -10.0f));
    track.set_gain(gain_of_db(-2.0f));
    rig.block();
    rig.block();
    CHECK(all_near(gains(rig, 2000 + 3 * kBlock), gain_of_db(-12.0f), "pushed 4 dB"));
    w = drained(s);
    CHECK(w.size() == 2 && near(w[1].value, -6.0f, 1e-3f));
    CHECK(near(track.static_gain(), gain_of_db(-6.0f)));
    CHECK(heap_untouched());
    return 0;
}

// RT2: a fader at its floor is silence in every mode, whatever the offset
// (ADR-0373 §6): in Read under a +20 dB lane, and in Touch held up from a
// -inf static, where a movement from -inf is no offset and nothing is written.
int test_a_fader_at_the_floor_is_silence() {
    {
        Rig rig("rel_floor_read");
        Track& track = *rig.session->tracks()[0];
        track.set_mix_gain(0.0f);
        CHECK(rig.load({{0, 20.0f}}));
        CHECK(rig.park(2000));
        rig.session->play();
        // The first rolling callback ramps in from what the stopped one
        // applied; from the next on the floor is exactly silence.
        for (int b = 0; b < 3; ++b) rig.block();
        CHECK(all_near(gains(rig, 2000 + 2 * kBlock), 0.0f, "floor in Read", 0.0f));
    }
    Rig rig("rel_floor_touch");
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_mix_gain(0.0f);
    track.set_automation(Track::Automation::Touch);
    CHECK(rig.load({{0, 20.0f}}));
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    (void)drained(s);
    track.set_touched(kAutoVolume, true);
    track.set_gain(gain_of_db(6.0f));
    rig.block();
    rig.block();
    CHECK(all_near(gains(rig, 2000 + 2 * kBlock), 0.0f, "floor in Touch", 0.0f));
    for (const AutomationWrite& x : drained(s)) CHECK(x.param != kAutoVolume);
    return 0;
}

// RT1: a mix revision published during a Touch pass. The static and the
// live fader come from the plan's one mix (mix_view()), so the written
// offset is the one found at the touch plus the plan's live minus the
// plan's static, never one revision's fader against another's static.
int test_a_mix_published_mid_pass_writes_one_revision() {
    Rig rig("rel_mix_publish");
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Touch);
    CHECK(rig.load(kRide));
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    track.set_touched(kAutoVolume, true);
    track.set_gain(gain_of_db(4.0f));
    rig.block();
    // Before the revision: the offset found at the touch plus 4 dB.
    const std::vector<AutomationWrite> before = drained(s);
    CHECK(!before.empty() && before[0].param == kAutoVolume);
    if (before.empty()) return 1;
    const float found = before[0].value - 4.0f;
    // The revision: the static and the held fader both at -6 dB.
    std::vector<uint64_t> owners{0};  // the same track as before
    rig.shape = [](sonora::PlaybackPlan& p) {
        p.mix_serial = 77;
        sonora::PlanTrackMix& m = p.track_mix[0];
        m.gain = gain_of_db(-6.0f);
        m.pan = -1.0f;
        m.automation = static_cast<uint8_t>(Track::Automation::Touch);
        m.touched = static_cast<uint8_t>(1u << kAutoVolume);
    };
    CHECK(rig.publish(kRide, {}, owners));
    rig.block();
    rig.block();
    // The plan's one view: live and static are both -6 dB, so the offset is
    // the one found at the touch, unmoved.
    const std::vector<AutomationWrite> w = drained(s);
    CHECK(!w.empty());
    for (const AutomationWrite& x : w) {
        if (x.param == kAutoVolume && x.frames != 0) CHECK(near(x.value, found, 1e-3f));
    }
    return 0;
}

// Trim: the fader's movement rides on the lane's shape and is written as
// a movement to add, not an offset.
int test_trim_adds_the_move_to_the_lane() {
    Rig rig("rel_trim");
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Trim);
    CHECK(rig.load(kRide));
    CHECK(rig.park(1000));
    track.set_touched(kAutoVolume, true);
    track.set_gain(gain_of_db(3.0f));
    s.play();
    rig.block();
    rig.block();
    uint64_t t = 1000 + 2 * kBlock;
    reset_heap_counts();
    for (int b = 0; b < 8; ++b, t += kBlock) {
        rig.block();
        for (uint32_t i = 0; i < kBlock; ++i) {
            const auto f = static_cast<int64_t>(t + i);
            const float want = source_value(5, 0, f) * expected_gain(kRide, f) * gain_of_db(3.0f);
            CHECK(near(rig.out[0][i], want, 1e-4f));
        }
    }
    CHECK(heap_untouched());
    const std::vector<AutomationWrite> w = drained(s);
    CHECK(!w.empty());
    for (const AutomationWrite& x : w) {
        if (x.param == kAutoPan) continue;
        CHECK(x.param == kWriteVolumeAdd && near(x.value, 3.0f, 1e-3f));
    }
    return 0;
}

// Write: flat at the offset the lane had where the pass began.
int test_write_holds_the_offset_from_the_start() {
    Rig rig("rel_write");
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_mix_gain(gain_of_db(-6.0f));
    CHECK(rig.load(kRide));
    CHECK(rig.park(2000));
    track.set_automation(Track::Automation::Write);
    s.play();
    for (int b = 0; b < 6; ++b) rig.block();
    // kRide is -20 dB at 2000.
    CHECK(all_near(gains(rig, 2000 + 5 * kBlock), gain_of_db(-26.0f), "write"));
    for (const AutomationWrite& x : drained(s)) {
        if (x.param == kAutoVolume) CHECK(near(x.value, -20.0f, 1e-3f));
    }
    return 0;
}

// The live roll, cut as a device cuts it, against a bounce in fixed
// blocks: a fader under a ride and a Trim pass, bit for bit.
std::vector<float> trimmed_roll(const std::vector<uint32_t>& sizes, uint32_t total) {
    Rig rig("rel_bounce");
    std::vector<float> got;
    Track& track = *rig.session->tracks()[0];
    track.set_mix_gain(gain_of_db(-4.5f));
    track.set_automation(Track::Automation::WriteTrim);
    if (!rig.load(kRide) || !rig.park(2500)) return got;
    track.set_gain(gain_of_db(-2.0f));
    rig.session->play();
    for (std::size_t k = 0; got.size() < total; ++k) {
        const uint32_t n = sizes[k % sizes.size()];
        rig.block(n);
        got.insert(got.end(), rig.out[0].begin(), rig.out[0].begin() + n);
    }
    got.resize(total);
    return got;
}

int test_live_and_bounce_null() {
    const std::vector<float> bounce = trimmed_roll({256}, 4000);
    const std::vector<float> live = trimmed_roll({37, 101, 256, 1, 200, 13, 128}, 4000);
    CHECK(bounce.size() == 4000 && live.size() == 4000);
    // The fader set before the roll ramps in over the first callback, as any
    // fader move does, so the two agree from the end of the longest one.
    for (std::size_t i = 256; i < bounce.size(); ++i) {
        if (bounce[i] != live[i]) {
            std::fprintf(stderr, "  frame %zu: %.9f against %.9f\n", 2500 + i,
                         static_cast<double>(bounce[i]), static_cast<double>(live[i]));
            return 1;
        }
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)(), const char* name) {
        ++run;
        if (f() != 0) {
            std::fprintf(stderr, "  in %s\n", name);
            ++failed;
        }
    };
    t(test_the_fader_shifts_the_whole_ride, "test_the_fader_shifts_the_whole_ride");
    t(test_a_fader_move_under_a_lane_is_heard_in_read,
      "test_a_fader_move_under_a_lane_is_heard_in_read");
    t(test_an_empty_lane_plays_the_fader, "test_an_empty_lane_plays_the_fader");
    t(test_the_ends_hold_outside_the_points, "test_the_ends_hold_outside_the_points");
    t(test_off_plays_the_fader_alone, "test_off_plays_the_fader_alone");
    t(test_touch_writes_the_offset_plus_the_move, "test_touch_writes_the_offset_plus_the_move");
    t(test_trim_adds_the_move_to_the_lane, "test_trim_adds_the_move_to_the_lane");
    t(test_write_holds_the_offset_from_the_start, "test_write_holds_the_offset_from_the_start");
    t(test_live_and_bounce_null, "test_live_and_bounce_null");
    t(test_a_fader_at_the_floor_is_silence, "test_a_fader_at_the_floor_is_silence");
    t(test_a_mix_published_mid_pass_writes_one_revision,
      "test_a_mix_published_mid_pass_writes_one_revision");
    if (failed != 0) {
        std::fprintf(stderr, "automation_relative: %d of %d failed (heap counter: %s)\n", failed,
                     run, heap_counter_scope());
        return 1;
    }
    std::printf("automation_relative: %d passed (heap counter: %s)\n", run, heap_counter_scope());
    return 0;
}
