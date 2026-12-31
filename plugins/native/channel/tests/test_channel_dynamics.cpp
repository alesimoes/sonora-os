// SPDX-License-Identifier: GPL-3.0-or-later
//
// Compressor and gate: thresholds, ratio, knee, make-up, mix, the attack and
// release times, gate range, hysteresis and hold, link and external key.
// Square waves hold |x| constant, so the static law and the times are exact.
#include <cmath>
#include <string>

#include "fixture.h"
#include "sonora/native/state.h"

namespace ch_test {

using namespace sonora::native::channel;

namespace {

Settings comp(float threshold, float ratio) {
    return {{kCompIn, 1.0f}, {kCompThreshold, threshold}, {kCompRatio, ratio}, {kCompSoft, 0.0f}};
}
Settings with(Settings a, const Settings& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
double out_db(const Settings& s, double in_db) {
    const Signal x = square(1.0, 200.0, in_db);
    return in_db + level_change_db(x, run(s, x));
}
#define EXPECT_DB(got, want)                                     \
    do {                                                         \
        const double g_ = (got), w_ = (want);                    \
        CHECK(std::fabs(g_ - w_) < 0.2, "%.2f, want %.2f", g_, w_); \
    } while (0)

void compressor_law() {
    EXPECT_DB(out_db(comp(-20.0f, 4.0f), -10.0), -17.5);
    EXPECT_DB(out_db(comp(-20.0f, 4.0f), -24.0), -24.0);
    EXPECT_DB(out_db(comp(-30.0f, 2.0f), -10.0), -20.0);
    EXPECT_DB(out_db(comp(-20.0f, 100.0f), -6.0), -20.0);  // the limiter end
    // Soft knee, 10 dB: (1/R - 1) * 5^2 / 20 at the threshold.
    EXPECT_DB(out_db(with(comp(-20.0f, 4.0f), {{kCompSoft, 1.0f}}), -20.0), -20.9375);
    EXPECT_DB(out_db(with(comp(-20.0f, 4.0f), {{kCompMakeup, 6.0f}}), -10.0), -11.5);
    const double wet = std::pow(10.0, -7.5 / 20.0);
    EXPECT_DB(out_db(with(comp(-20.0f, 4.0f), {{kCompMix, 50.0f}}), -10.0), -10.0 + to_db(0.5 + 0.5 * wet));
    EXPECT_DB(out_db(with(comp(-20.0f, 4.0f), {{kCompIn, 0.0f}}), -10.0), -10.0);
}

// The reduction in dB at each sample of a level step up at 0.5 s and down at
// 1.5 s, over 5 s.
struct Step {
    Signal in, out;
    static constexpr std::size_t kUp = 24000, kDown = 72000;
    double reduction(std::size_t i) const { return -gain_sample_db(in, out, i); }
    // Samples from `from` until the reduction passes `level`.
    double seconds_to(std::size_t from, double level, bool rising) const {
        for (std::size_t i = from; i < in.size(); ++i)
            if (rising ? reduction(i) >= level : reduction(i) <= level) return (i - from) / kFs;
        return 1e9;
    }
};
Step step(const Settings& s, double low_db, double high_db) {
    Step r;
    r.in = concat(concat(square(0.5, 200.0, low_db), square(1.0, 200.0, high_db)), square(3.5, 200.0, low_db));
    r.out = run(s, r.in);
    return r;
}
#define EXPECT_TIME(got, want)                                                      \
    do {                                                                            \
        const double g_ = (got), w_ = (want);                                       \
        CHECK(std::fabs(g_ - w_) <= 0.1 * w_ + 2.0 / kFs, "%.5f s, want %.5f s", g_, w_); \
    } while (0)

void compressor_times() {
    // -10 dB over -30 at 4:1: 15 dB of reduction.
    const double full = 15.0, up = full * (1.0 - std::exp(-1.0));
    for (const float fast : {0.0f, 1.0f}) {
        const Step r = step(with(comp(-30.0f, 4.0f), {{kCompFast, fast}}), -60.0, -10.0);
        EXPECT_TIME(r.seconds_to(Step::kUp, up, true), fast > 0.5f ? 0.003 : 0.030);
    }
    for (const float release : {0.05f, 0.2f, 0.8f, 1.2f}) {
        const Settings s = with(comp(-30.0f, 4.0f), {{kCompFast, 1.0f}, {kCompRelease, release}});
        const Step log = step(s, -60.0, -10.0);
        // Log: the release time is the time to recover 90 %.
        EXPECT_TIME(log.seconds_to(Step::kDown, full * 0.1, false), release);
        // Linear: 20 dB per release time, so half of the 15 dB in 0.375 of it.
        const Step lin = step(with(s, {{kCompLinRelease, 1.0f}}), -60.0, -10.0);
        EXPECT_TIME(lin.seconds_to(Step::kDown, full / 2.0, false), release * 7.5 / 20.0);
        EXPECT_TIME(lin.seconds_to(Step::kDown, 0.05, false), release * (full - 0.05) / 20.0);
    }
}

Settings gate(float threshold, float mode, float range = 40.0f) {
    return {{kGateIn, 1.0f}, {kGateThreshold, threshold}, {kGateMode, mode}, {kGateRange, range}};
}

void gate_law() {
    EXPECT_DB(out_db(gate(-40.0f, 0.0f), -30.0), -30.0);
    EXPECT_DB(out_db(gate(-40.0f, 0.0f), -50.0), -90.0);
    EXPECT_DB(out_db(gate(-40.0f, 0.0f, 12.0f), -50.0), -62.0);
    EXPECT_DB(out_db(gate(-20.0f, 0.0f, 12.0f), -30.0), -42.0);
    // Expander 2:1: 10 dB under the threshold loses 10 dB more, to the range.
    EXPECT_DB(out_db(gate(-40.0f, 1.0f), -30.0), -30.0);
    EXPECT_DB(out_db(gate(-40.0f, 1.0f), -50.0), -60.0);
    EXPECT_DB(out_db(gate(-30.0f, 1.0f, 6.0f), -50.0), -56.0);
    EXPECT_DB(out_db(with(gate(-40.0f, 0.0f), {{kGateIn, 0.0f}}), -50.0), -50.0);
}

void gate_hysteresis_and_hold() {
    // Opened at -20, then 2 dB or 6 dB under a -40 threshold with 4 dB of hysteresis.
    for (const double after : {-42.0, -46.0}) {
        const Signal x = concat(square(0.5, 200.0, -20.0), square(3.0, 200.0, after));
        const double g = level_change_db(x, run(gate(-40.0f, 0.0f), x));
        if (after > -44.0) CHECK(std::fabs(g) < 0.1, "closed inside the hysteresis: %.2f", g);
        else CHECK(g < -39.0, "open beyond the hysteresis: %.2f", g);
    }
    // The 10 ms envelope takes (-20 - -44) / 8.686 = 2.76 time constants to
    // fall to the close level; the hold runs from there.
    for (const float hold : {0.0f, 0.5f}) {
        const Settings s = with(gate(-40.0f, 0.0f), {{kGateHold, hold}});
        const Step r = step(s, -90.0, -20.0);
        const double closing = r.seconds_to(Step::kDown, 1.0, true);
        CHECK(closing > hold + 0.02 && closing < hold + 0.06, "hold %.1f s: began to close after %.3f s", hold, closing);
    }
}

void gate_times() {
    for (const float release : {0.05f, 0.2f, 1.2f}) {
        // Expander: the release runs on the instantaneous level, no envelope.
        const Step r = step(with(gate(-30.0f, 1.0f), {{kGateRelease, release}}), -50.0, -10.0);
        // 90 % of the way shut.
        EXPECT_TIME(r.seconds_to(Step::kDown, 20.0 * 0.9, true), release);
    }
    for (const float fast : {0.0f, 1.0f}) {
        const Step r = step(with(gate(-30.0f, 1.0f), {{kGateFast, fast}}), -50.0, -10.0);
        EXPECT_TIME(r.seconds_to(Step::kUp, 20.0 * std::exp(-1.0), false), fast > 0.5f ? 0.0001 : 0.0015);
    }
}

// Sessions saved when the travel was 0.1 to 4 s hold seconds: they clamp.
void release_travel() {
    auto p = make({});
    std::string err;
    CHECK(load_state(*p,
                     "{\"processor\": \"org.sonora.channel\", \"state_version\": 1, "
                     "\"params\": {\"comp_release\": 4.0, \"gate_release\": 2.5}}",
                     err));
    CHECK(p->param(kCompRelease) == 1.2f && p->param(kGateRelease) == 1.2f, "old long releases: %.3f %.3f",
          p->param(kCompRelease), p->param(kGateRelease));
    for (const std::uint32_t id : {static_cast<std::uint32_t>(kCompRelease), static_cast<std::uint32_t>(kGateRelease)}) {
        const auto& info = p->descriptor().params[id];
        CHECK(info.min == 0.05f && info.max == 1.2f && info.def == 0.4f, "%s travel %.2f..%.2f, default %.2f",
              info.id, info.min, info.max, info.def);
    }
}

void link_and_external_key() {
    const Signal loud = square(1.0, 200.0, -6.0), quiet = square(1.0, 200.0, -30.0);
    for (const float link : {1.0f, 0.0f}) {
        auto p = make(with(comp(-20.0f, 4.0f), {{kLink, link}}), 2);
        Signal l(loud.size()), r(loud.size());
        for (std::size_t pos = 0; pos + 128 <= loud.size(); pos += 128) {
            const float* in[2] = {loud.data() + pos, quiet.data() + pos};
            float* out[2] = {l.data() + pos, r.data() + pos};
            p->process({in, out, nullptr, 2, 0, 128}, nullptr, 0, {});
        }
        const std::size_t at = 40000;
        const double right = gain_sample_db(quiet, r, at), left = gain_sample_db(loud, l, at);
        if (link > 0.5f) CHECK(std::fabs(left - right) < 0.05 && right < -10.0, "linked: %.2f %.2f", left, right);
        else CHECK(left < -10.0 && std::fabs(right) < 0.05, "unlinked: %.2f %.2f", left, right);
    }
    const Settings s = with(comp(-20.0f, 4.0f), {{kExternalSc, 1.0f}});
    auto p = make(s);
    const Signal y = run(*p, quiet, 128, {}, &loud);
    EXPECT_DB(level_change_db(quiet, y), -10.5);
    EXPECT_DB(level_change_db(quiet, run(comp(-20.0f, 4.0f), quiet)), 0.0);
    // Listen: what the detector hears, not the input.
    auto l = make(with(s, {{kListen, 1.0f}}));
    EXPECT_DB(level_change_db(quiet, run(*l, quiet, 128, {}, &loud)), 24.0);
}

}  // namespace

void dynamics_tests() {
    compressor_law();
    compressor_times();
    gate_law();
    gate_hysteresis_and_hold();
    gate_times();
    release_travel();
    link_and_external_key();
}

}  // namespace ch_test
