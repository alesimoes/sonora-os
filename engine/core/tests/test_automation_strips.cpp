// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's volume lane and a track's mute lane on the audio thread
// (ADR-0027 §10): the lane is an offset on the Master's fader, exact on the
// 32-frame grid and equal outside it; a mute step silences the track after
// one declicked callback; Off ignores both; no heap in process(). The
// returns' and the sends' lanes play through the plan builder's plan in
// engine/control's test_bounce_strip_automation.
#include "automation_rig.h"

namespace {

// -12 dB on the Master's fader over [2000, 4000), a step at each end.
const std::vector<PlanAutoPoint> kMasterDip = {
    {0, 0.0f}, {2000, 0.0f}, {2000, -12.0f}, {4000, -12.0f}, {4000, 0.0f}};
// The track plays until 3000, then is muted.
const std::vector<PlanAutoPoint> kMuteAt3000 = {{0, 0.0f}, {3000, 0.0f}, {3000, 1.0f}};

constexpr uint64_t kStart = 1000;
constexpr int kBlocks = 40;

struct Roll {
    std::vector<float> out;
    bool heap_clean = false;
};

// Rolled from kStart for kBlocks callbacks; out[i] is frame kStart + i.
Roll roll(const std::string& name, const std::vector<PlanAutoPoint>& master,
          const std::vector<PlanAutoPoint>& mute, bool track_off = false) {
    Roll r;
    Rig rig(name);
    rig.master_volume = master;
    rig.track_mute = mute;
    if (track_off) rig.session->tracks()[0]->set_automation(Track::Automation::Off);
    if (!rig.load({}) || !rig.park(kStart)) return r;
    reset_heap_counts();
    rig.session->play();
    for (int b = 0; b < kBlocks; ++b) {
        rig.block();
        r.out.insert(r.out.end(), rig.out[0].begin(), rig.out[0].begin() + kBlock);
    }
    r.heap_clean = heap_untouched();
    return r;
}

float at(const Roll& r, uint64_t frame) { return r.out[static_cast<std::size_t>(frame - kStart)]; }

double rms(const Roll& r, uint64_t from, uint64_t to) {
    double sum = 0.0;
    for (uint64_t f = from; f < to; ++f) sum += static_cast<double>(at(r, f)) * at(r, f);
    return std::sqrt(sum / static_cast<double>(to - from));
}

int test_master_lane_is_an_offset_on_the_fader() {
    const Roll plain = roll("strip_plain", {}, {});
    const Roll dip = roll("strip_dip", kMasterDip, {});
    CHECK(!plain.out.empty() && plain.out.size() == dip.out.size());
    CHECK(plain.heap_clean && dip.heap_clean);
    const float g = gain_of_db(-12.0f);
    // Whole grid cells inside the dip: the lane exactly.
    for (uint64_t f = 2016; f < 3968; ++f) CHECK(near(at(dip, f), at(plain, f) * g, 1e-5f));
    // Outside it, past the first callback's crossfade: the fader alone.
    for (uint64_t f = kStart + 2 * kBlock; f < 1984; ++f) CHECK(near(at(dip, f), at(plain, f), 1e-6f));
    for (uint64_t f = 4032; f < kStart + kBlocks * kBlock; ++f) {
        CHECK(near(at(dip, f), at(plain, f), 1e-6f));
    }
    const double diff = 20.0 * std::log10(rms(dip, 2048, 3968) / rms(plain, 2048, 3968));
    std::printf("  master lane: %.4f dB over [2048, 3968)\n", diff);
    CHECK(std::fabs(diff + 12.0) <= 0.05);
    return 0;
}

int test_mute_step_silences_after_one_declicked_callback() {
    const Roll plain = roll("strip_mute_plain", {}, {});
    const Roll muted = roll("strip_mute", {}, kMuteAt3000);
    CHECK(!plain.out.empty() && plain.out.size() == muted.out.size());
    CHECK(plain.heap_clean && muted.heap_clean);
    // The callback holding 3000 starts before it, so it still plays; the
    // next one fades out; every one after is silent.
    const uint64_t fades = kStart + ((3000 - kStart) / kBlock + 1) * kBlock;
    for (uint64_t f = kStart + kBlock; f < fades; ++f) CHECK(at(muted, f) == at(plain, f));
    for (uint64_t f = fades; f < fades + kBlock; ++f) {
        CHECK(std::fabs(at(muted, f)) <= std::fabs(at(plain, f)) + 1e-7f);
    }
    for (uint64_t f = fades + kBlock; f < kStart + kBlocks * kBlock; ++f) CHECK(at(muted, f) == 0.0f);
    // Off ignores the lane.
    const Roll off = roll("strip_mute_off", {}, kMuteAt3000, true);
    const Roll off_plain = roll("strip_mute_off_plain", {}, {}, true);
    CHECK(off.out == off_plain.out);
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
    t(test_master_lane_is_an_offset_on_the_fader, "test_master_lane_is_an_offset_on_the_fader");
    t(test_mute_step_silences_after_one_declicked_callback,
      "test_mute_step_silences_after_one_declicked_callback");
    if (failed != 0) {
        std::fprintf(stderr, "automation_strips: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("automation_strips: %d passed\n", run);
    return 0;
}
