// SPDX-License-Identifier: GPL-3.0-or-later
//
// The monitor's alarms (ADR-0354 section 6) on an injected clock:
//   - over target only with a target set and an integrated reading;
//   - true peak latches until reset, and a reset ignores the old maximum
//     still in flight for kRearmMs;
//   - the correlation alarm needs the whole hold time under the threshold,
//     starts over when it recovers or the reading goes, and is strict (a
//     correlation exactly at the threshold is not under it);
//   - a dead engine lights nothing and does not lose the latch;
//   - thresholds load from and save to the store.
#include <cmath>
#include <cstdio>

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

[[maybe_unused]] static bool approx(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

#include <cstdint>

#include "loudness/loudness_alarms.h"

using namespace sonora::ui;

namespace {

struct Store : AlarmSettingsStore {
    AlarmThresholds held;
    int saves = 0;
    AlarmThresholds load() const override { return held; }
    void save(const AlarmThresholds& t) override {
        held = t;
        ++saves;
    }
};

AlarmInputs in(float integrated, float tp, float corr) { return {true, integrated, tp, corr}; }

}  // namespace

int main() {
    int64_t now = 0;
    auto clock = [&now]() { return now; };

    // Over target.
    {
        LoudnessAlarms a(clock);
        a.update(in(-22.5f, -20.0f, 1.0f));   // target -23, tolerance 1: inside
        CHECK(!a.state().over_target);
        a.update(in(-21.9f, -20.0f, 1.0f));
        CHECK(a.state().over_target);
        a.update(in(-200.0f, -20.0f, 1.0f));   // nothing integrated yet
        CHECK(!a.state().over_target);
        AlarmThresholds t = a.thresholds();
        t.target_enabled = false;
        a.setThresholds(t);
        a.update(in(-10.0f, -20.0f, 1.0f));
        CHECK(!a.state().over_target);
    }
    // True peak: latched until reset; the old maximum right after a reset is ignored.
    {
        LoudnessAlarms a(clock);
        now = 1000;
        a.update(in(-23.0f, -1.5f, 1.0f));
        CHECK(!a.state().true_peak);
        a.update(in(-23.0f, -0.5f, 1.0f));
        CHECK(a.state().true_peak);
        now = 5000;
        a.update(in(-23.0f, -30.0f, 1.0f));   // the peak is long gone: the LED stays
        CHECK(a.state().true_peak);
        a.reset();
        CHECK(!a.state().true_peak);
        now = 5000 + LoudnessAlarms::kRearmMs - 1;
        a.update(in(-23.0f, -0.5f, 1.0f));   // the engine's old maximum, not yet reset there
        CHECK(!a.state().true_peak);
        now = 5000 + LoudnessAlarms::kRearmMs;
        a.update(in(-23.0f, -0.5f, 1.0f));
        CHECK(a.state().true_peak);
    }
    // Correlation: the whole hold time, restarted by a recovery or a gap.
    {
        LoudnessAlarms a(clock);
        now = 0;
        a.update(in(-23.0f, -20.0f, -0.5f));
        now = 2999;
        a.update(in(-23.0f, -20.0f, -0.5f));
        CHECK(!a.state().correlation);
        now = 3000;
        a.update(in(-23.0f, -20.0f, -0.5f));
        CHECK(a.state().correlation);
        now = 3100;
        a.update(in(-23.0f, -20.0f, 0.5f));
        CHECK(!a.state().correlation);
        now = 4000;
        a.update(in(-23.0f, -20.0f, -0.5f));   // the count starts again
        now = 6999;
        a.update(in(-23.0f, -20.0f, -0.5f));
        CHECK(!a.state().correlation);
        now = 7000;
        a.update(in(-23.0f, -20.0f, -0.5f));
        CHECK(a.state().correlation);
        // No reading is not a low correlation, and breaks the count.
        now = 8000;
        a.update(in(-23.0f, -20.0f, 2.0f));
        CHECK(!a.state().correlation);
        now = 8500;
        a.update(in(-23.0f, -20.0f, -0.5f));
        now = 11400;
        a.update(in(-23.0f, -20.0f, -0.5f));
        CHECK(!a.state().correlation);
        now = 11500;
        a.update(in(-23.0f, -20.0f, -0.5f));
        CHECK(a.state().correlation);
        // Exactly at the threshold is not under it.
        now = 20000;
        a.update(in(-23.0f, -20.0f, 0.0f));
        now = 30000;
        a.update(in(-23.0f, -20.0f, 0.0f));
        CHECK(!a.state().correlation);
    }
    // A dead engine lights nothing; the true-peak latch survives it.
    {
        LoudnessAlarms a(clock);
        now = 0;
        a.update(in(-10.0f, -0.5f, -0.5f));
        CHECK(a.state().over_target && a.state().true_peak);
        a.update(AlarmInputs{});   // not alive
        CHECK(!a.state().any());
        a.update(in(-23.0f, -30.0f, 1.0f));
        CHECK(a.state().true_peak);
    }
    // Thresholds come from the store, go back to it, and nonsense is clamped.
    {
        Store store;
        store.held.target_lufs = -16.0;
        store.held.ceiling_dbtp = -2.0;
        LoudnessAlarms a(clock, &store);
        CHECK(a.thresholds().target_lufs == -16.0);
        AlarmThresholds t = a.thresholds();
        t.tolerance_lu = -3.0;
        t.correlation_hold_ms = -5;
        t.correlation_min = -0.2;
        a.setThresholds(t);
        CHECK(store.saves == 1);
        CHECK(store.held.tolerance_lu == 0.0 && store.held.correlation_hold_ms == 0);
        CHECK(store.held.correlation_min == -0.2);
        // The ceiling of -2 dBTP applies.
        now = 100;
        a.update(in(-16.0f, -2.5f, 1.0f));
        CHECK(!a.state().true_peak);
        a.update(in(-16.0f, -1.5f, 1.0f));
        CHECK(a.state().true_peak);
    }
    return 0;
}
