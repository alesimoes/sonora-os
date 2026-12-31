// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's figures (ADR-0419): the last 10 s from two cumulative
// messages, a new generation, and the level-matched difference.
#include <cmath>
#include <cstdio>

#include "loudness/balance_curves.h"

namespace {

using namespace sonora;
using namespace sonora::ui;

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

constexpr double kRate = 48000.0;   // 10 s is 59 windows

api::BalanceSpectra message(uint32_t generation, uint64_t frames, double power) {
    api::BalanceSpectra s;
    s.generation = generation;
    s.frames = frames;
    s.state = api::BalanceState::Running;
    s.master.fill(power);
    return s;
}

void the_last_ten_seconds() {
    BalanceHistory history;
    CHECK(history.average().frames == 0);
    history.push(message(1, 100, 1.0));
    CHECK(history.recent(kRate).frames == 100);   // less than 10 s apart: all of it
    // 60 more windows at power 3: the mean is (100 + 180) / 160.
    history.push(message(1, 160, 280.0 / 160.0));
    CHECK(history.average().frames == 160);
    const BalanceSpan recent = history.recent(kRate);
    CHECK(recent.frames == 60 && std::fabs(recent.master[7] - 3.0) < 1e-9);
    history.push(message(2, 4, 5.0));
    CHECK(history.recent(kRate).frames == 4 && history.average().master[0] == 5.0);
}

void the_difference_ignores_level() {
    spectral_match::Curve reference;
    reference.fill(-40.0);
    BalanceSpan mix;
    mix.frames = 10;
    mix.master.fill(0.1);
    mix.master[60] = 0.4;   // +6 dB at one point
    const BalanceComparison c = compare_balance(mix, {reference});
    CHECK(c.has_mix && c.has_reference);
    CHECK(std::fabs(c.difference.db[10]) < 1e-9 && std::fabs(c.difference.db[60] - 6.02) < 0.01);
    CHECK(std::fabs(c.mix_db[60] - c.reference_db[60] - c.difference.db[60]) < 1e-9);
    CHECK(!compare_balance(BalanceSpan{}, {reference}).has_mix);
    CHECK(!compare_balance(mix, {}).has_reference);
}

}  // namespace

int main() {
    the_last_ten_seconds();
    the_difference_ignores_level();
    if (failures != 0) return 1;
    std::puts("balance curves: ok");
    return 0;
}
