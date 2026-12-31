// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's figures (ADR-0419): the last 10 s from two cumulative
// messages, a new generation, and the level-matched difference.
#include <cmath>
#include <cstdio>

#include "loudness/balance_curves.h"
#include "loudness/balance_shares.h"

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

void the_bus_that_is_there() {
    BalanceSpan span;
    span.frames = 10;
    for (int s = 0; s < 7; ++s) {
        BalanceSpan::Source source;
        source.strip_id = static_cast<uint64_t>(s);
        source.power.fill(s == 3 ? 10.0 : 1.0);
        span.sources.push_back(source);
    }
    const BalanceSourceNamer namer = [](api::BalanceSourceKind, uint64_t id) {
        return BalanceSourceInfo{"Bus " + std::to_string(id), static_cast<int>(id)};
    };
    const std::vector<ShareSlice> stack = stack_shares(span, namer);
    CHECK(stack.size() == 6 && stack[0].name == "Bus 3" && stack.back().name == "Other");
    CHECK(std::fabs(stack[0].share[0] - 10.0 / 16.0) < 1e-9 && std::fabs(stack.back().share[0] - 2.0 / 16.0) < 1e-9);
    spectral_match::Region region;
    region.first = 40;
    region.last = 44;
    region.peak = 42;
    region.peak_db = 3.0;
    const RegionOwner owner = name_region(region, span, namer);
    CHECK(owner.text == "Bus 3 63%" && owner.colour == 3);
    CHECK(name_region(region, BalanceSpan{}, namer).text.empty());
}

}  // namespace

int main() {
    the_last_ten_seconds();
    the_difference_ignores_level();
    the_bus_that_is_there();
    if (failures != 0) return 1;
    std::puts("balance curves: ok");
    return 0;
}
