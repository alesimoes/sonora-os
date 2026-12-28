// SPDX-License-Identifier: GPL-3.0-or-later
//
// The timer-paced host against a played schedule of callbacks (timer_pacer.h),
// on a simulated clock. Regressions, heard as an amp strip dropping out:
// a callback that began more than half a period late was slept through, and
// one late callback left the host a whole period behind from then on.
#include "timer_pacer.h"

#include <cstdint>
#include <cstdio>
#include <vector>

using namespace sonora;
using namespace sonora::plugin_host;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

constexpr uint64_t kMs = 1'000'000;
constexpr uint64_t kStart = 1000 * kMs;
constexpr int kWarmUp = 10;

struct Plan {
    uint64_t period = plugin::period_ns_of(1024, 48000);
    uint64_t submit = 1'200'000;   // from a callback's beginning to this host's node
    uint64_t length = 7 * kMs;     // the whole callback
    uint64_t compute = 6 * kMs;    // the chain
    bool in_plan = true;           // false: no callback ever submits to it
    int callbacks = 200;
    // How late callback `at` begins; its stamp stays on the grid.
    int late_at = -1;
    uint64_t late = 0;
};

struct Result {
    int misses = 0;              // callbacks that could not collect the block before
    int looks = 0;               // times the host woke
    uint64_t last_delay = 0;     // submit to start, last block
};

// The engine's half in time order (rt.cpp, depth 1): a callback publishes its
// stamp, at its node collects and submits if the host is idle, then ticks.
struct Engine {
    const Plan& p;
    Result& r;
    uint64_t cb = 0, submitted = 0, submitted_at = 0, completed = 0, completed_at = 0;
    uint32_t tick = 0;
    int k = 0, part = 0;
    uint64_t begin(int i) const { return kStart + uint64_t(i) * p.period + 100'000 + (i == p.late_at ? p.late : 0); }
    uint64_t next() const { return begin(k) + (part == 0 ? 0 : part == 1 ? p.submit : p.length); }
    void run_to(uint64_t now) {
        while (k < p.callbacks && next() <= now) {
            const uint64_t t = next();
            if (part == 0) cb = kStart + uint64_t(k) * p.period;
            if (part == 1 && p.in_plan) {
                const bool idle = completed == submitted && completed_at <= t;
                // The first callbacks may fall in the sleep of an engine not
                // yet calling back (kStaleSleepNs).
                if (k >= kWarmUp && !idle) ++r.misses;
                if (idle) {
                    ++submitted;
                    submitted_at = t;
                }
            }
            if (part == 2) ++tick;
            if (++part == 3) {
                part = 0;
                ++k;
            }
        }
    }
};

Result play(const Plan& p) {
    Result r;
    Engine e{p, r};
    TimerPacer pacer(p.period);
    uint64_t now = kStart - p.period;
    const uint64_t end = kStart + uint64_t(p.callbacks) * p.period;
    uint64_t last = 0;
    while (now < end) {
        e.run_to(now);
        ++r.looks;
        if (e.submitted != last) {
            pacer.found(e.cb, e.tick);
            r.last_delay = now - e.submitted_at;
            last = e.submitted;
            now += p.compute;
            // Known to the engine at its own time only: what it does before
            // `now` still finds the block running.
            e.completed_at = now;
            e.completed = last;
            continue;
        }
        const uint64_t at = pacer.wake_at(e.cb, e.tick, now);
        CHECK(at > now);
        if (at <= now) break;
        now = at;
    }
    return r;
}

void test_steady() {
    const Result r = play({});
    CHECK(r.misses == 0);
    CHECK(r.last_delay <= 2 * kLatePollNs);
}

// The stall measured on the owner's session: the callback begins past half
// the period, with time left for the chain.
void test_late_callback_is_not_slept_through() {
    Plan p;
    p.late_at = 50;
    p.late = 12 * kMs;
    p.compute = 5 * kMs;
    const Result r = play(p);
    CHECK(r.misses == 0);
    CHECK(r.last_delay <= 2 * kLatePollNs);
}

// A block that cannot be done in time costs its own miss, and the host is
// back on time after it instead of a period behind.
void test_one_miss_does_not_leave_the_host_behind() {
    for (const uint64_t compute : {200'000ull, 1'000'000ull, 6'000'000ull, 9'000'000ull}) {
        for (uint64_t late = 1 * kMs; late <= 20 * kMs; late += kMs) {
            Plan p;
            p.compute = compute;
            p.late_at = 50;
            p.late = late;
            const Result r = play(p);
            CHECK(r.misses <= 1);
            CHECK(r.last_delay <= 2 * kLatePollNs);
        }
    }
}

// Callbacks that submit and end before the first look: one look finds the
// block, one more per period settles the next sleep, and no polling.
void test_a_short_callback_costs_no_polling() {
    Plan p;
    p.period = plugin::period_ns_of(128, 48000);
    p.submit = 10'000;
    p.length = 20'000;
    p.compute = 100'000;
    const Result r = play(p);
    CHECK(r.misses == 0);
    CHECK(r.looks <= 3 * p.callbacks + 40);
}

// A host no callback submits to stops looking when the callback ends.
void test_a_host_out_of_the_plan_stops_at_the_tick() {
    Plan p;
    p.in_plan = false;
    p.length = 2 * kMs;
    const Result r = play(p);
    CHECK(r.looks <= p.callbacks * int(2 * kMs / kLatePollNs + 4) + 20);
}

void test_an_engine_that_stopped_is_not_polled() {
    TimerPacer pacer(20 * kMs);
    CHECK(pacer.wake_at(0, 0, kStart) == kStart + kStaleSleepNs);
    const uint64_t now = kStart + 81 * kMs;
    CHECK(pacer.wake_at(kStart, 5, now) == now + kStaleSleepNs);
}

}  // namespace

int main() {
    test_steady();
    test_late_callback_is_not_slept_through();
    test_one_miss_does_not_leave_the_host_behind();
    test_a_short_callback_costs_no_polling();
    test_a_host_out_of_the_plan_stops_at_the_tick();
    test_an_engine_that_stopped_is_not_polled();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("timer_pacer: ok");
    return 0;
}
