// SPDX-License-Identifier: GPL-3.0-or-later
//
// Read automation (ADR-0027 §2, §4): a lane's value at a frame, the lanes
// played from the plan on a 32-frame timeline grid, the same output however
// the callbacks are cut, a locate mid-ramp crossfaded over one callback and
// exact after it, a loop wrap taking the lane at the loop start with no
// fade, Off playing the static fader, a pan lane, a static parameter's change
// ramped on a partly automated track, and no allocation. Live writes (§3):
// Touch plays and stamps the fader while held and returns to the lane over
// the return time (to the static value where there is no lane, over the
// configured AutoMatch time; a new plan or a Load ends the return over one
// callback), Latch holds until the stop, Write writes every parameter
// and splits a span at the loop's end, a full ring is counted.
#include "automation_rig.h"

namespace {

int test_lane_value() {
    const std::vector<PlanAutoPoint> lane = {
        {1000, 0.0f}, {2000, -20.0f}, {2000, -6.0f}, {3000, -6.0f}};
    const auto n = static_cast<uint32_t>(lane.size());
    CHECK(sonora::auto_lane_value(lane.data(), n, 0) == 0.0f);        // held before
    CHECK(sonora::auto_lane_value(lane.data(), n, 1000) == 0.0f);
    CHECK(sonora::auto_lane_value(lane.data(), n, 1500) == -10.0f);   // linear
    CHECK(near(sonora::auto_lane_value(lane.data(), n, 1999), -19.98f));
    CHECK(sonora::auto_lane_value(lane.data(), n, 2000) == -6.0f);    // the step's second
    CHECK(sonora::auto_lane_value(lane.data(), n, 2500) == -6.0f);
    CHECK(sonora::auto_lane_value(lane.data(), n, 1 << 30) == -6.0f); // held after
    const PlanAutoPoint one{500, 3.0f};
    CHECK(sonora::auto_lane_value(&one, 1, 0) == 3.0f);
    CHECK(sonora::auto_lane_value(&one, 1, 9000) == 3.0f);
    // #243 review: two finite points whose difference overflows a float,
    // as a plugin parameter's range allows, still give a finite value.
    const std::vector<PlanAutoPoint> wide = {{0, -FLT_MAX}, {1000, FLT_MAX}};
    CHECK(sonora::auto_lane_value(wide.data(), 2, 500) == 0.0f);
    const float quarter = sonora::auto_lane_value(wide.data(), 2, 250);
    CHECK(std::isfinite(quarter) && near(quarter / FLT_MAX, -0.5f));
    return 0;
}

// Rolled from `start` for `blocks`, every frame against the lane.
bool rolls_the_lane(Rig& rig, uint64_t start, int blocks, const char* what) {
    uint64_t t = start;
    for (int b = 0; b < blocks; ++b) {
        rig.block();
        for (uint32_t i = 0; i < kBlock; ++i, ++t) {
            const auto f = static_cast<int64_t>(t);
            const float want = source_value(5, 0, f) * expected_gain(kRide, f);
            if (!near(rig.out[0][i], want)) {
                std::fprintf(stderr, "  %s: frame %lld plays %.7f, want %.7f\n", what,
                             static_cast<long long>(f), static_cast<double>(rig.out[0][i]),
                             static_cast<double>(want));
                return false;
            }
        }
    }
    return true;
}

int test_read_plays_the_lane() {
    Rig rig("read");
    CHECK(rig.load(kRide));
    CHECK(rig.park(3500));
    rig.session->play();
    reset_heap_counts();
    // Across the bottom of the ramp, the hold and the step at 6000.
    CHECK(rolls_the_lane(rig, 3500, 30, "read"));
    CHECK(heap_untouched());
    return 0;
}

// The output for frames [start, start + total) cut into `sizes`, repeated.
std::vector<float> rolled(const std::vector<uint32_t>& sizes, uint64_t start, uint32_t total) {
    Rig rig("split");
    std::vector<float> got;
    if (!rig.load(kRide) || !rig.park(start)) return got;
    rig.session->play();
    for (std::size_t k = 0; got.size() < total; ++k) {
        const uint32_t n = sizes[k % sizes.size()];
        rig.block(n);
        got.insert(got.end(), rig.out[0].begin(), rig.out[0].begin() + n);
    }
    got.resize(total);
    return got;
}

int test_block_split_invariance() {
    const std::vector<float> a = rolled({64}, 3000, 4000);
    const std::vector<float> b = rolled({37, 101, 256, 1, 200, 13, 128}, 3000, 4000);
    CHECK(a.size() == 4000 && b.size() == 4000);
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            std::fprintf(stderr, "  frame %zu: %.9f against %.9f\n", 3000 + i,
                         static_cast<double>(a[i]), static_cast<double>(b[i]));
            return 1;
        }
    }
    return 0;
}

int test_locate_mid_ramp() {
    Rig rig("locate");
    CHECK(rig.load(kRide));
    CHECK(rig.park(1000));
    rig.session->play();
    CHECK(rolls_the_lane(rig, 1000, 6, "before"));
    const int64_t last = 1000 + 6 * kBlock - 1;
    const float was = expected_gain(kRide, last);
    // Rolling, to the steep part of the ramp: the callback that lands there
    // crossfades from where the fader was.
    // The locate gate, as test_playback_mix does it: the target resident
    // first, so the callback plays it rather than a miss.
    sonora::DiskReader& r = rig.session->reader();
    const uint64_t gen = r.serve(rig.session->plans().current(), nullptr, 3000,
                                 rig.session->transport().locates_applied() + 1);
    r.run_pass();
    CHECK(r.resident() == gen);
    const uint64_t misses = rig.session->playback_misses();
    CHECK(rig.session->post_locate(3000));
    rig.block();
    CHECK(rig.session->playback_misses() == misses);
    CHECK(rig.session->transport().playhead() == 3000 + kBlock);
    const float first = rig.out[0][0] / source_value(5, 0, 3000);
    const float lane = expected_gain(kRide, 3000);
    if (!(std::fabs(first - was) < std::fabs(lane - was) * 0.05f)) {
        std::fprintf(stderr, "  first %.6f, was %.6f, lane %.6f\n", static_cast<double>(first),
                     static_cast<double>(was), static_cast<double>(lane));
    }
    CHECK(std::fabs(first - was) < std::fabs(lane - was) * 0.05f);
    const auto end = static_cast<int64_t>(3000 + kBlock - 1);
    CHECK(near(rig.out[0][kBlock - 1], source_value(5, 0, end) * expected_gain(kRide, end)));
    // And the lane itself from the next callback.
    CHECK(rolls_the_lane(rig, 3000 + kBlock, 4, "after"));
    return 0;
}

int test_loop_wrap() {
    Rig rig("loop");
    CHECK(rig.load(kRide));
    CHECK(rig.loop(1000, 3000));
    CHECK(rig.park(900));
    rig.session->play();
    uint64_t t = 900;
    // Three passes; blocks of 97 straddle B at different offsets.
    for (int b = 0; b < 70; ++b) {
        rig.block();
        for (uint32_t i = 0; i < kBlock; ++i) {
            const auto f = static_cast<int64_t>(t);
            const float want = source_value(5, 0, f) * expected_gain(kRide, f);
            if (!near(rig.out[0][i], want)) {
                std::fprintf(stderr, "  block %d frame %u (timeline %lld): %.7f, want %.7f\n", b,
                             i, static_cast<long long>(f), static_cast<double>(rig.out[0][i]),
                             static_cast<double>(want));
                return 1;
            }
            if (++t == 3000) t = 1000;
        }
    }
    return 0;
}

int test_off_and_pan() {
    Rig rig("off");
    // Pan from hard left to hard right over [0, 4000); no volume lane.
    const std::vector<PlanAutoPoint> sweep = {{0, -1.0f}, {4000, 1.0f}};
    CHECK(rig.load({}, sweep));
    Track& track = *rig.session->tracks()[0];
    CHECK(rig.park(2000));
    rig.session->play();
    rig.block();
    // Frame 2016 is on the grid, where the pan is the lane's, about 0.008;
    // a mono track pans by sqrt((1 -+ pan) / 2) at pan_exponent 0.5.
    const int64_t f = 2016;
    const uint32_t i = static_cast<uint32_t>(f - 2000);
    const float pan = sonora::auto_lane_value(sweep.data(), 2, f);
    CHECK(near(pan, 0.008f, 1e-4f));
    CHECK(near(rig.out[0][i], source_value(5, 0, f) * std::sqrt((1.0f - pan) * 0.5f)));
    CHECK(near(rig.out[1][i], source_value(5, 0, f) * std::sqrt((1.0f + pan) * 0.5f)));

    // Off: the static pan, hard left, after one crossfading callback.
    track.set_automation(Track::Automation::Off);
    rig.block();
    rig.block();
    for (uint32_t k = 0; k < kBlock; ++k) {
        const auto g = static_cast<int64_t>(2000 + 2 * kBlock + k);
        CHECK(rig.out[0][k] == source_value(5, 0, g));
        CHECK(rig.out[1][k] == 0.0f);
    }
    return 0;
}

// The coefficient each output frame of the last block applied, from `start`.
std::vector<float> applied(const Rig& rig, int side, int64_t start) {
    std::vector<float> g(kBlock);
    for (uint32_t i = 0; i < kBlock; ++i) {
        g[i] = rig.out[side][i] / source_value(5, 0, start + i);
    }
    return g;
}

// From `from` to `to` in equal steps across the block, ending on `to` exactly:
// the ADR-0009 §4.5 ramp, not a step on its first frame.
bool ramps(const std::vector<float>& g, float from, float to, const char* what) {
    const float step = (to - from) / static_cast<float>(kBlock);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float want = from + step * static_cast<float>(i + 1);
        if (!near(g[i], want, 1e-4f)) {
            std::fprintf(stderr, "  %s: frame %u applies %.6f, want %.6f\n", what, i,
                         static_cast<double>(g[i]), static_cast<double>(want));
            return false;
        }
    }
    return true;
}

bool holds(const std::vector<float>& g, float value, const char* what) {
    for (uint32_t i = 0; i < kBlock; ++i) {
        if (!near(g[i], value, 1e-4f)) {
            std::fprintf(stderr, "  %s: frame %u applies %.6f, want %.6f\n", what, i,
                         static_cast<double>(g[i]), static_cast<double>(value));
            return false;
        }
    }
    return true;
}

int test_level_change_on_a_pan_lane_ramps() {
    Rig rig("level_on_pan");
    // Flat hard left: out[0] is the signal times the static level.
    CHECK(rig.load({}, {{0, -1.0f}}));
    Track& track = *rig.session->tracks()[0];
    const float low = gain_of_db(-40.0f);
    track.set_gain(low);
    CHECK(rig.park(2000));
    rig.session->play();
    rig.block();
    int64_t t = 2000 + kBlock;
    rig.block();
    CHECK(holds(applied(rig, 0, t), low, "settled"));
    t += kBlock;

    track.set_gain(1.0f);
    reset_heap_counts();
    rig.block();
    CHECK(heap_untouched());
    CHECK(ramps(applied(rig, 0, t), low, 1.0f, "up"));
    t += kBlock;
    rig.block();
    CHECK(holds(applied(rig, 0, t), 1.0f, "after"));
    return 0;
}

int test_pan_change_on_a_volume_lane_ramps() {
    Rig rig("pan_on_level");
    CHECK(rig.load({{0, 0.0f}}));
    Track& track = *rig.session->tracks()[0];
    CHECK(rig.park(2000));
    rig.session->play();
    rig.block();
    int64_t t = 2000 + kBlock;
    rig.block();
    CHECK(holds(applied(rig, 0, t), 1.0f, "settled left"));
    CHECK(holds(applied(rig, 1, t), 0.0f, "settled right"));
    t += kBlock;

    track.set_pan(1.0f);
    reset_heap_counts();
    rig.block();
    CHECK(heap_untouched());
    CHECK(ramps(applied(rig, 0, t), 1.0f, 0.0f, "left"));
    CHECK(ramps(applied(rig, 1, t), 0.0f, 1.0f, "right"));
    t += kBlock;
    rig.block();
    CHECK(holds(applied(rig, 0, t), 0.0f, "after left"));
    CHECK(holds(applied(rig, 1, t), 1.0f, "after right"));
    return 0;
}

// --- live writes (ADR-0027 §3) ---

using sonora::AutomationWrite;

std::vector<AutomationWrite> drained(Session& s) {
    std::vector<AutomationWrite> got(4096);
    got.resize(s.take_automation_writes(got.data(), got.size()));
    return got;
}

// What a Touch return from `from_db` at `r` toward a flat lane at `lane_db`
// applies at frame f, by the grid rule.
float expected_return(float from_db, float lane_db, int64_t r, int64_t len, int64_t f) {
    const auto at = [&](int64_t g) {
        if (g < r - kAutoGridFrames || g >= r + len) return gain_of_db(lane_db);
        if (g < r) return gain_of_db(from_db);
        const float x = static_cast<float>(g - r) / static_cast<float>(len);
        return gain_of_db(from_db + (lane_db - from_db) * x);
    };
    const int64_t g0 = f - f % kAutoGridFrames;
    const float c0 = at(g0);
    const float c1 = at(g0 + kAutoGridFrames);
    return c0 + (c1 - c0) * (static_cast<float>(f - g0) / static_cast<float>(kAutoGridFrames));
}

int test_touch_plays_and_writes_the_fader() {
    Rig rig("touch");
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Touch);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    int64_t t = 2000 + kBlock;
    rig.block();
    const float lane = gain_of_db(-40.0f);
    CHECK(holds(applied(rig, 0, t), lane, "untouched"));
    t += kBlock;
    CHECK(drained(s).empty());

    // Held 12 dB over the 0 dB static: the lane's offset at the touch plus
    // the movement (ADR-0373), crossfaded in over one callback.
    const float ridden = gain_of_db(-28.0f);
    track.set_gain(gain_of_db(12.0f));
    track.set_touched(kAutoVolume, true);
    reset_heap_counts();
    rig.block();
    CHECK(heap_untouched());
    CHECK(ramps(applied(rig, 0, t), lane, ridden, "touch"));
    const int64_t first = t;
    t += kBlock;
    rig.block();
    CHECK(holds(applied(rig, 0, t), ridden, "held"));
    t += kBlock;
    std::vector<AutomationWrite> w = drained(s);
    CHECK(w.size() == 2);
    if (w.size() != 2) return 1;
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(w[i].pass == 1 && w[i].track == 0 && w[i].param == kAutoVolume);
        CHECK(w[i].frame == static_cast<uint64_t>(first) + i * kBlock && w[i].frames == kBlock);
        CHECK(near(w[i].value, -28.0f, 1e-3f));
    }

    // Released: back to the lane over the return time, from the ride.
    track.set_touched(kAutoVolume, false);
    reset_heap_counts();
    rig.block();
    CHECK(heap_untouched());
    const int64_t r = t;
    const auto len = static_cast<int64_t>(s.touch_return_frames());
    CHECK(len == 12000);
    w = drained(s);
    CHECK(w.size() == 1 && w[0].frames == 0 && w[0].frame == static_cast<uint64_t>(r) &&
          near(w[0].value, -28.0f, 1e-3f));
    t += kBlock;
    rig.block();
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float want = expected_return(-28.0f, -40.0f, r, len, t + i);
        CHECK(near(applied(rig, 0, t)[i], want, 1e-4f));
    }
    // Not snapped to the lane: still near the ride a few blocks on.
    CHECK(applied(rig, 0, t)[kBlock - 1] > gain_of_db(-29.0f));
    CHECK(drained(s).empty());

    // A stop ends the pass, and the release is not replayed by a locate.
    CHECK(s.automation_passes_ended() == 0);
    s.stop_playback();
    rig.block();
    CHECK(s.automation_passes_ended() == 1);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    rig.block();
    CHECK(holds(applied(rig, 0, 2000 + kBlock), lane, "after the pass"));
    return 0;
}

// Touch on a track with no lane (ADR-0027 §8, slice 4): ride +6 dB over a
// -6 dB static and release, the control thread putting the static back in
// the atomic before the audio thread sees the release, as
// PlaybackController::touch() does. Rolled in `block`-frame callbacks so the
// release lands on frame 4000. `out` gets every frame from 4000 to the
// return's end plus 4 callbacks; nonzero on a failed check.
constexpr int64_t kReleaseAt = 4000;
constexpr float kStaticDb = -6.0f;
constexpr float kRideDb = 6.0f;

// `during`, when set, runs before each callback of the return with the
// frame that callback starts at; `owners` are the plan's from the start.
// `static_late`: the release callback runs before the played value is back
// at the static, as when it falls between the two stores of
// PlaybackController::touch(); Track::static_gain() holds it throughout.
using DuringReturn = std::function<void(Rig&, int64_t)>;

// `right`, when given, gets out[1] (row 1) as `out` gets out[0].
int touch_returns_to_static(uint32_t block, uint32_t automatch_ms, std::vector<float>& out,
                            int64_t& len, const DuringReturn& during = {},
                            const std::vector<uint64_t>& owners = {},
                            std::vector<float>* right = nullptr, bool static_late = false) {
    Rig rig("touch_no_lane", owners.empty() ? 1 : static_cast<int>(owners.size()), automatch_ms,
            72 * kChunk);
    rig.rows = owners.empty() ? 1 : static_cast<uint32_t>(owners.size());
    CHECK(rig.load({}));
    if (!owners.empty()) CHECK(rig.publish({}, {}, owners));
    Session& s = *rig.session;
    for (std::size_t e = 1; e < s.tracks().size(); ++e) {
        s.tracks()[e]->set_pan(1.0f);
        // The static too: a return moved onto this row reads static_gain().
        s.tracks()[e]->set_mix_gain(gain_of_db(kStaticDb));
        s.tracks()[e]->set_automation(Track::Automation::Touch);
    }
    Track& track = *s.tracks()[0];
    track.set_mix_gain(gain_of_db(kStaticDb));
    track.set_automation(Track::Automation::Touch);
    const auto start = static_cast<uint64_t>(kReleaseAt - 4 * static_cast<int64_t>(block));
    CHECK(rig.park(start));
    s.play();
    rig.block(block);
    rig.block(block);
    track.set_gain(gain_of_db(kRideDb));
    track.set_touched(kAutoVolume, true);
    rig.block(block);
    rig.block(block);
    CHECK(!drained(s).empty());

    track.set_touched(kAutoVolume, false);
    if (!static_late) track.set_gain(gain_of_db(kStaticDb));
    len = static_cast<int64_t>(s.touch_return_frames());
    out.clear();
    if (right != nullptr) right->clear();
    reset_heap_counts();
    for (int64_t t = kReleaseAt; t < kReleaseAt + len + 4 * static_cast<int64_t>(block);
         t += block) {
        if (during) during(rig, t);
        rig.block(block);
        if (static_late && t == kReleaseAt) track.set_gain(gain_of_db(kStaticDb));
        for (uint32_t i = 0; i < block; ++i) {
            out.push_back(rig.out[0][i] / source_value(5, 0, t + i));
            if (right != nullptr) right->push_back(rig.out[1][i] / source_value(5, 0, t + i));
        }
    }
    CHECK(heap_untouched());
    // The release marks what was heard, not the static it found in the
    // atomic: the writer's return starts there too.
    const std::vector<AutomationWrite> w = drained(s);
    CHECK(w.size() == 1);
    if (w.size() != 1) return 1;
    CHECK(w[0].frames == 0 && w[0].frame == static_cast<uint64_t>(kReleaseAt));
    // An offset on the static (ADR-0373): the ride's 12 dB over it.
    CHECK(near(w[0].value, kRideDb - kStaticDb, 1e-3f));
    return 0;
}

// The audio is the return lane the writer writes (a line in dB from the
// ride to the static over the return time), frame for frame from the
// callback after the release; no step at the release; the static after.
// The callback starting at index `loose` (a new plan's) may crossfade into
// the curve from the last value applied, as on any new plan: there a frame
// lies between that value and the curve.
bool glides_like_the_lane(const std::vector<float>& g, uint32_t block, int64_t len,
                          std::size_t loose = SIZE_MAX) {
    const float ride = gain_of_db(kRideDb);
    const float fixed = gain_of_db(kStaticDb);
    for (std::size_t i = 0; i < g.size(); ++i) {
        const int64_t f = kReleaseAt + static_cast<int64_t>(i);
        // The release callback crossfades from the ride into the curve,
        // which starts at the ride: within a hair of it, never a step.
        if (i < block) {
            if (!(g[i] <= ride * 1.0001f && g[i] > ride * 0.97f)) {
                std::fprintf(stderr, "  release: frame %lld applies %.6f\n",
                             static_cast<long long>(f), static_cast<double>(g[i]));
                return false;
            }
            continue;
        }
        const float want = f >= kReleaseAt + len + kAutoGridFrames
                               ? fixed
                               : expected_return(kRideDb, kStaticDb, kReleaseAt, len, f);
        const bool crossfade = i >= loose && i < loose + block && loose > 0;
        const float lo = crossfade ? std::min(g[loose - 1], want) : want;
        const float hi = crossfade ? std::max(g[loose - 1], want) : want;
        if (!(near(g[i], want, 1e-4f) ||
              (crossfade && g[i] >= lo * 0.9999f && g[i] <= hi * 1.0001f))) {
            std::fprintf(stderr, "  return: frame %lld applies %.6f, want %.6f\n",
                         static_cast<long long>(f), static_cast<double>(g[i]),
                         static_cast<double>(want));
            return false;
        }
    }
    return true;
}

int test_touch_with_no_lane_returns_to_the_static_value() {
    std::vector<float> g;
    int64_t len = 0;
    CHECK(touch_returns_to_static(kBlock, 250, g, len) == 0);
    CHECK(len == 12000);
    CHECK(glides_like_the_lane(g, kBlock, len));
    // Still near the ride a few callbacks on: a glide, not a snap.
    CHECK(g.size() > 6 * kBlock && g[6 * kBlock] > gain_of_db(kRideDb - 1.0f));

    // Cut into other callbacks the glide is the same function of the frame:
    // bit for bit once both are past their release callback.
    std::vector<float> h;
    CHECK(touch_returns_to_static(64, 250, h, len) == 0);
    CHECK(glides_like_the_lane(h, 64, len));
    const std::size_t n = std::min(g.size(), h.size());
    for (std::size_t i = 2 * kBlock; i < n; ++i) {
        if (g[i] != h[i]) {
            std::fprintf(stderr, "  split: frame %zu applies %.9g and %.9g\n", i,
                         static_cast<double>(g[i]), static_cast<double>(h[i]));
            CHECK(g[i] == h[i]);
            break;
        }
    }
    return 0;
}

// The release callback finds the ride still in gain(): it returns to
// static_gain(), so the audio is the writer's lane from the next callback
// (#282 review: it aimed one callback at the ride, then crossfaded).
int test_a_release_before_the_static_returns_to_the_static() {
    std::vector<float> g;
    int64_t len = 0;
    CHECK(touch_returns_to_static(kBlock, 250, g, len, {}, {}, nullptr, true) == 0);
    CHECK(glides_like_the_lane(g, kBlock, len));
    return 0;
}

// An edit mid-return publishes a new plan, which ends the return (ADR-0131
// §4): the edit's callback crossfades from what played to the static, and
// the static plays from the next one on, never a glide restarted from a
// stale target. Owners unchanged, and with none.
int test_a_new_plan_ends_the_return() {
    const int64_t edit_at = kReleaseAt + 10 * static_cast<int64_t>(kBlock);
    const auto at = static_cast<std::size_t>(edit_at - kReleaseAt);
    const float fixed = gain_of_db(kStaticDb);
    for (const std::vector<uint64_t>& owners :
         {std::vector<uint64_t>{}, std::vector<uint64_t>{11}}) {
        std::vector<float> g;
        int64_t len = 0;
        bool published = false;
        const DuringReturn edit = [&](Rig& rig, int64_t t) {
            if (t == edit_at) published = rig.publish({}, {}, owners);
        };
        CHECK(touch_returns_to_static(kBlock, 250, g, len, edit, owners) == 0);
        CHECK(published);
        CHECK(g.size() > at + 2 * kBlock);
        const std::vector<float> before(g.begin(), g.begin() + static_cast<std::ptrdiff_t>(at));
        CHECK(glides_like_the_lane(before, kBlock, len));
        const float from = g[at - 1];
        CHECK(from > fixed * 1.5f);
        for (std::size_t i = at; i < g.size(); ++i) {
            const bool crossfade = i < at + kBlock;
            const bool ok = crossfade ? g[i] <= from * 1.0001f && g[i] >= fixed * 0.9999f
                                      : near(g[i], fixed, 1e-4f);
            if (!ok) {
                std::fprintf(stderr, "  after the edit: index %zu applies %.6f\n", i,
                             static_cast<double>(g[i]));
                CHECK(ok);
            }
        }
        CHECK(near(g[at + kBlock - 1], fixed, 1e-4f));
    }
    return 0;
}

// automation.write (ADR-0131 §4): a track with no region (empty, its input
// monitored) glides back from a released Touch as a playing track does.
int test_an_empty_monitored_track_glides_back() {
    Rig rig("touch_empty", 2, 250, 72 * kChunk);
    rig.empty_rows = 1;
    CHECK(rig.load({}));
    Session& s = *rig.session;
    for (float& x : rig.in) x = 0.5f;
    Track& track = *s.tracks()[1];
    track.set_pan(1.0f);
    track.set_input(0);
    track.set_monitor(Track::Monitor::Input);
    track.set_mix_gain(gain_of_db(kStaticDb));
    track.set_automation(Track::Automation::Touch);
    const auto start = static_cast<uint64_t>(kReleaseAt - 4 * static_cast<int64_t>(kBlock));
    CHECK(rig.park(start));
    CHECK(near(rig.out[1][0], 0.5f * gain_of_db(kStaticDb)));
    s.play();
    rig.block();
    rig.block();
    track.set_gain(gain_of_db(kRideDb));
    track.set_touched(kAutoVolume, true);
    rig.block();
    rig.block();
    CHECK(!drained(s).empty());
    track.set_touched(kAutoVolume, false);
    track.set_gain(gain_of_db(kStaticDb));
    const auto len = static_cast<int64_t>(s.touch_return_frames());
    std::vector<float> g;
    for (int64_t t = kReleaseAt; t < kReleaseAt + len + 4 * static_cast<int64_t>(kBlock);
         t += kBlock) {
        rig.block();
        for (uint32_t i = 0; i < kBlock; ++i) g.push_back(rig.out[1][i] / 0.5f);
    }
    CHECK(glides_like_the_lane(g, kBlock, len));
    return 0;
}

// A plan swapping two tracks' rows ends the return on the row it left and
// on the row it reached, as any new plan does (ADR-0131 §4), and
// forget_latches() (a Load) ends every return.
int test_a_return_stays_with_its_track() {
    const int64_t edit_at = kReleaseAt + 10 * static_cast<int64_t>(kBlock);
    const float fixed = gain_of_db(kStaticDb);
    std::vector<float> g;
    std::vector<float> moved;
    int64_t len = 0;
    bool published = false;
    // Both tracks rest at the same static and mode, so the atomics need not
    // follow the swap as adopt_track_mix() would make them.
    const DuringReturn swap = [&](Rig& rig, int64_t t) {
        if (t == edit_at) published = rig.publish({}, {}, {12, 11});
    };
    CHECK(touch_returns_to_static(kBlock, 250, g, len, swap, {11, 12}, &moved) == 0);
    CHECK(published);
    const auto after = static_cast<std::size_t>(edit_at - kReleaseAt) + kBlock;
    CHECK(g.size() > after + kBlock && moved.size() == g.size());
    for (std::size_t i = after; i < after + kBlock && i < g.size(); ++i) {
        if (!near(g[i], fixed, 1e-4f)) {
            std::fprintf(stderr, "  left: index %zu applies %.6f\n", i, static_cast<double>(g[i]));
            CHECK(near(g[i], fixed, 1e-4f));
            break;
        }
    }
    // Track 11 on row 1 is at its static too, not gliding on.
    for (std::size_t i = after; i < after + kBlock && i < moved.size(); ++i) {
        if (!near(moved[i], fixed, 1e-4f)) {
            std::fprintf(stderr, "  arrived: index %zu applies %.6f\n", i,
                         static_cast<double>(moved[i]));
            CHECK(near(moved[i], fixed, 1e-4f));
            break;
        }
    }

    const DuringReturn load = [&](Rig& rig, int64_t t) {
        if (t == edit_at) rig.session->forget_latches();
    };
    CHECK(touch_returns_to_static(kBlock, 250, g, len, load) == 0);
    for (std::size_t i = after; i < after + kBlock && i < g.size(); ++i) {
        if (!near(g[i], fixed, 1e-4f)) {
            std::fprintf(stderr, "  forgotten: index %zu applies %.6f\n", i,
                         static_cast<double>(g[i]));
            CHECK(near(g[i], fixed, 1e-4f));
            break;
        }
    }
    return 0;
}

// A fader held through a Load (#302 review B1): the control thread clears
// the touch flags and calls forget_latches(), then publishes the Load's
// plan, whose track reuses the old id. The release that callback sees is
// the Load's, not the operator's, and starts no return: the static plays
// from the callback after. `pending`: the plan before the Load still
// carries the touch in a pending mix, so the release is seen only on the
// Load plan's first callback, after the owners are followed.
int load_with_a_fader_held(bool pending) {
    Rig rig(pending ? "load_held_pending" : "load_held", 1, 250, 72 * kChunk);
    CHECK(rig.load({}));
    CHECK(rig.publish({}, {}, {11}));
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_gain(gain_of_db(kStaticDb));
    track.set_automation(Track::Automation::Touch);
    CHECK(rig.park(static_cast<uint64_t>(kReleaseAt - 4 * static_cast<int64_t>(kBlock))));
    s.play();
    rig.block();
    track.set_gain(gain_of_db(kRideDb));
    track.set_touched(kAutoVolume, true);
    rig.block();
    rig.block();
    CHECK(!drained(s).empty());

    const auto mix = [](uint32_t serial, float db, uint8_t touched) {
        return [=](sonora::PlaybackPlan& p) {
            p.mix_serial = serial;
            sonora::PlanTrackMix& m = p.track_mix[0];
            m.gain = gain_of_db(db);
            m.pan = -1.0f;
            m.automation = static_cast<uint8_t>(Track::Automation::Touch);
            m.touched = touched;
        };
    };
    if (pending) {
        rig.shape = mix(5, kRideDb, static_cast<uint8_t>(1u << kAutoVolume));
        CHECK(rig.publish({}, {}, {11}));
    }
    // EngineControlServer::drop_pass(), then the Load's document mix.
    track.set_touched(kAutoVolume, false);
    track.set_gain(gain_of_db(kStaticDb));
    s.forget_latches();
    if (pending) {
        rig.block();
        rig.shape = mix(6, kStaticDb, 0);
    }
    CHECK(rig.publish({}, {}, {11}));
    rig.block();
    const auto t = static_cast<int64_t>(s.transport().playhead());
    rig.block();
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float g = rig.out[0][i] / source_value(5, 0, t + i);
        if (!near(g, gain_of_db(kStaticDb), 1e-4f)) {
            std::fprintf(stderr, "  after the Load: frame %lld applies %.6f\n",
                         static_cast<long long>(t + i), static_cast<double>(g));
            CHECK(near(g, gain_of_db(kStaticDb), 1e-4f));
            break;
        }
    }
    return 0;
}

int test_a_load_with_a_fader_held_starts_no_return() {
    // Both run whatever the first gives: they are two routes to one bug.
    const int direct = load_with_a_fader_held(false);
    const int pending = load_with_a_fader_held(true);
    CHECK(direct == 0);
    CHECK(pending == 0);
    return 0;
}

// --automatch-ms (SessionConfig::touch_return_ms) shortens the audio's
// return as it shortens the writer's, which reads touch_return_frames().
int test_automatch_time_sets_the_return() {
    std::vector<float> g;
    int64_t len = 0;
    CHECK(touch_returns_to_static(kBlock, 100, g, len) == 0);
    CHECK(len == 4800);
    CHECK(glides_like_the_lane(g, kBlock, len));
    // At the static from the return's end on, well before 250 ms.
    const auto end = static_cast<std::size_t>(len + kAutoGridFrames);
    CHECK(g.size() > end && near(g[end], gain_of_db(kStaticDb), 1e-4f));
    // Out of range is clamped to 10 ms .. 5 s, never 0 frames.
    CHECK(Rig("automatch_low", 1, 0).session->touch_return_frames() == 480);
    CHECK(Rig("automatch_high", 1, 60000).session->touch_return_frames() == 240000);
    return 0;
}

int test_latch_holds_until_stop() {
    Rig rig("latch");
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Latch);
    track.set_gain(0.5f);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    track.set_touched(kAutoVolume, true);
    rig.block();
    track.set_touched(kAutoVolume, false);
    rig.block();
    int64_t t = 2000 + 3 * kBlock;
    rig.block();
    // The lane's -40 dB offset plus the fader's -6 dB from the static
    // (ADR-0373), held after the release.
    const float moved = -40.0f + 20.0f * std::log10(0.5f);
    CHECK(holds(applied(rig, 0, t), gain_of_db(moved), "latched after the release"));
    const std::vector<AutomationWrite> w = drained(s);
    // Touch and every block since, no release mark.
    CHECK(w.size() == 3);
    for (const AutomationWrite& x : w) CHECK(x.frames == kBlock && near(x.value, moved, 1e-3f));

    s.stop_playback();
    rig.block();
    CHECK(s.automation_passes_ended() == 1);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    rig.block();
    CHECK(holds(applied(rig, 0, 2000 + kBlock), gain_of_db(-40.0f), "lane on the next pass"));
    CHECK(drained(s).empty());
    return 0;
}

// #178 review: a Load while rolling keeps the roll going on the new
// session's plan, whose tracks share engine indices with the old one's. A
// Latch held from the old session must not carry over: the track plays its
// lane again at once and stops writing, while the pass number stays the
// roll's.
int test_forgotten_latches_play_the_lane() {
    Rig rig("forget");
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Latch);
    track.set_gain(0.5f);
    CHECK(s.automation_pass() == 0);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    track.set_touched(kAutoVolume, true);
    rig.block();
    track.set_touched(kAutoVolume, false);
    rig.block();
    CHECK(s.automation_pass() == 1);
    CHECK(drained(s).size() == 2);

    s.forget_latches();
    int64_t t = 2000 + 3 * kBlock;
    reset_heap_counts();
    rig.block();
    CHECK(heap_untouched());
    const float lane = gain_of_db(-40.0f);
    CHECK(ramps(applied(rig, 0, t), gain_of_db(-40.0f + 20.0f * std::log10(0.5f)), lane,
                "unlatched"));
    t += kBlock;
    rig.block();
    CHECK(holds(applied(rig, 0, t), lane, "the lane"));
    CHECK(drained(s).empty());
    CHECK(s.automation_pass() == 1);

    s.stop_playback();
    rig.block();
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    CHECK(s.automation_pass() == 2);
    return 0;
}

// ADR-0027 §8 slice 2: a Latch belongs to the document track that took it,
// and the audio thread knows the tracks by the plan's owners, not by a mix
// serial: a plan that puts them back where the atomics already hold them
// carries none, and a block may never see the plan in between. Track 102
// latched on engine track 1; the next plan puts it on engine track 0: the
// latch goes there, and 100, arriving on 1, writes nothing.
int test_a_latch_moves_with_its_owner() {
    Rig rig("owner", 2);
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    CHECK(rig.publish({{0, -40.0f}}, {}, {100, 102}));
    for (const auto& t : s.tracks()) t->set_automation(Track::Automation::Latch);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    s.tracks()[1]->set_touched(kAutoVolume, true);
    rig.block();
    s.tracks()[1]->set_touched(kAutoVolume, false);
    rig.block();
    std::vector<AutomationWrite> w = drained(s);
    CHECK(w.size() == 2);
    for (const AutomationWrite& x : w) CHECK(x.track == 1 && x.track_id == 102);

    CHECK(rig.publish({{0, -40.0f}}, {}, {102, 100}));
    for (int b = 0; b < 3; ++b) {
        reset_heap_counts();
        rig.block();
        CHECK(heap_untouched());
        w = drained(s);
        CHECK(w.size() == 1);
        // Its document track with it: the drain files it by that (#262
        // review N1).
        for (const AutomationWrite& x : w) {
            CHECK(x.track == 0 && x.track_id == 102 && x.frames == kBlock);
        }
    }
    // A track the plan does not name keeps no latch: none came with it.
    CHECK(rig.publish({{0, -40.0f}}, {}, {104, 100}));
    rig.block();
    CHECK(drained(s).empty());
    return 0;
}

// #262 review L1: a track still on its row keeps its latch without the
// scan, and the remap gives what the scan gave: a plan that moves nothing,
// one that moves every track, and one that drops a track for a row naming
// none. Latches on 102 and 106; which engine tracks write, and for whom.
int test_owners_remap_on_and_off_their_rows() {
    Rig rig("owner_rows", 4);
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    CHECK(rig.publish({{0, -40.0f}}, {}, {100, 102, 104, 106}));
    for (const auto& t : s.tracks()) t->set_automation(Track::Automation::Latch);
    CHECK(rig.park(2000));
    s.play();
    rig.block();
    s.tracks()[1]->set_touched(kAutoVolume, true);
    s.tracks()[3]->set_touched(kAutoVolume, true);
    rig.block();
    s.tracks()[1]->set_touched(kAutoVolume, false);
    s.tracks()[3]->set_touched(kAutoVolume, false);
    rig.block();
    (void)drained(s);
    // {engine track, document track} of each write in the next block.
    const auto writes_after = [&](const std::vector<uint64_t>& owners) {
        std::vector<std::pair<uint32_t, uint64_t>> got;
        if (!rig.publish({{0, -40.0f}}, {}, owners)) return got;
        reset_heap_counts();
        rig.block();
        if (!heap_untouched()) got.push_back({99, 0});
        for (const AutomationWrite& x : drained(s)) got.push_back({x.track, x.track_id});
        return got;
    };
    using Got = std::vector<std::pair<uint32_t, uint64_t>>;
    CHECK((writes_after({100, 102, 104, 106}) == Got{{1, 102}, {3, 106}}));
    CHECK((writes_after({106, 100, 102, 104}) == Got{{0, 106}, {2, 102}}));
    CHECK((writes_after({106, 100, 102, 104}) == Got{{0, 106}, {2, 102}}));
    CHECK((writes_after({106, 104, 0, 100}) == Got{{0, 106}}));
    return 0;
}

int test_write_writes_every_parameter_and_splits_at_the_wrap() {
    Rig rig("write");
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Write);
    track.set_gain(0.25f);
    CHECK(rig.loop(1000, 3000));
    CHECK(rig.park(2950));
    s.play();
    reset_heap_counts();
    rig.block();
    CHECK(heap_untouched());
    // The lane's offset where the pass began plus the fader's movement from
    // the 0 dB static (ADR-0373): -40 + -12.04 dB.
    const float moved = 20.0f * std::log10(0.25f);
    CHECK(near(rig.out[0][0], source_value(5, 0, 2950) * gain_of_db(-40.0f + moved), 1e-6f));
    const std::vector<AutomationWrite> w = drained(s);
    // Volume and pan, each [2950, 3000) then [1000, 1047).
    CHECK(w.size() == 4);
    if (w.size() != 4) return 1;
    CHECK(w[0].param == kAutoVolume && w[0].frame == 2950 && w[0].frames == 50);
    CHECK(w[1].param == kAutoVolume && w[1].frame == 1000 && w[1].frames == kBlock - 50);
    CHECK(near(w[0].value, -40.0f + moved, 1e-3f));
    CHECK(w[2].param == kAutoPan && w[2].frame == 2950 && w[3].frame == 1000);
    CHECK(w[2].value == -1.0f);
    return 0;
}

// A Touch held through the loop's end writes its two spans, then the release
// just after the wrap lands on the loop's start side, not at the loop's end.
int test_touch_held_across_the_wrap_splits_and_releases_after_it() {
    Rig rig("touch_wrap");
    CHECK(rig.load({{0, -40.0f}}));
    Session& s = *rig.session;
    Track& track = *s.tracks()[0];
    track.set_automation(Track::Automation::Touch);
    CHECK(rig.loop(1000, 3000));
    CHECK(rig.park(2850));
    s.play();
    rig.block();
    CHECK(drained(s).empty());
    track.set_gain(0.25f);
    track.set_touched(kAutoVolume, true);
    rig.block();
    const std::vector<AutomationWrite> w = drained(s);
    CHECK(w.size() == 2);
    if (w.size() != 2) return 1;
    CHECK(w[0].param == kAutoVolume && w[0].frame == 2947 && w[0].frames == 53);
    CHECK(w[1].param == kAutoVolume && w[1].frame == 1000 && w[1].frames == kBlock - 53);
    const float moved = -40.0f + 20.0f * std::log10(0.25f);
    CHECK(near(w[0].value, moved, 1e-3f) && near(w[1].value, moved, 1e-3f));
    track.set_touched(kAutoVolume, false);
    rig.block();
    const std::vector<AutomationWrite> r = drained(s);
    CHECK(r.size() == 1 && r[0].frames == 0);
    if (r.size() == 1) CHECK(r[0].frame == 1000 + (kBlock - 53));
    return 0;
}

int test_a_full_ring_is_counted() {
    Rig rig("full");
    CHECK(rig.load({}));
    Session& s = *rig.session;
    s.tracks()[0]->set_automation(Track::Automation::Write);
    CHECK(rig.loop(1000, 6000));
    CHECK(rig.park(1000));
    s.play();
    reset_heap_counts();
    // Never drained: two writes a block until the ring is full. The ring is
    // sized from the track and aux-return counts (ADR-0027 §10), so the bound
    // is far past any capacity rather than a count that matches one.
    for (int b = 0; b < 200000 && s.automation_write_overruns() == 0; ++b) rig.block();
    CHECK(heap_untouched());
    CHECK(s.automation_write_overruns() > 0);
    const std::vector<AutomationWrite> w = drained(s);
    CHECK(!w.empty() && w.front().frame == 1000);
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
    t(test_lane_value, "test_lane_value");
    t(test_read_plays_the_lane, "test_read_plays_the_lane");
    t(test_block_split_invariance, "test_block_split_invariance");
    t(test_locate_mid_ramp, "test_locate_mid_ramp");
    t(test_loop_wrap, "test_loop_wrap");
    t(test_off_and_pan, "test_off_and_pan");
    t(test_level_change_on_a_pan_lane_ramps, "test_level_change_on_a_pan_lane_ramps");
    t(test_pan_change_on_a_volume_lane_ramps, "test_pan_change_on_a_volume_lane_ramps");
    t(test_touch_plays_and_writes_the_fader, "test_touch_plays_and_writes_the_fader");
    t(test_touch_with_no_lane_returns_to_the_static_value,
      "test_touch_with_no_lane_returns_to_the_static_value");
    t(test_a_release_before_the_static_returns_to_the_static,
      "test_a_release_before_the_static_returns_to_the_static");
    t(test_a_new_plan_ends_the_return, "test_a_new_plan_ends_the_return");
    t(test_an_empty_monitored_track_glides_back, "test_an_empty_monitored_track_glides_back");
    t(test_a_return_stays_with_its_track, "test_a_return_stays_with_its_track");
    t(test_a_load_with_a_fader_held_starts_no_return,
      "test_a_load_with_a_fader_held_starts_no_return");
    t(test_automatch_time_sets_the_return, "test_automatch_time_sets_the_return");
    t(test_latch_holds_until_stop, "test_latch_holds_until_stop");
    t(test_forgotten_latches_play_the_lane, "test_forgotten_latches_play_the_lane");
    t(test_a_latch_moves_with_its_owner, "test_a_latch_moves_with_its_owner");
    t(test_owners_remap_on_and_off_their_rows, "test_owners_remap_on_and_off_their_rows");
    t(test_touch_held_across_the_wrap_splits_and_releases_after_it,
      "test_touch_held_across_the_wrap_splits_and_releases_after_it");
    t(test_write_writes_every_parameter_and_splits_at_the_wrap,
      "test_write_writes_every_parameter_and_splits_at_the_wrap");
    t(test_a_full_ring_is_counted, "test_a_full_ring_is_counted");
    if (failed != 0) {
        std::fprintf(stderr, "automation: %d of %d failed (heap counter: %s)\n", failed, run,
                     heap_counter_scope());
        return 1;
    }
    std::printf("automation: %d passed (heap counter: %s)\n", run, heap_counter_scope());
    return 0;
}
