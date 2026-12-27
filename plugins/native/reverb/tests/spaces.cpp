// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plate, Chamber, Room and Hall (reverb.h, Space) against quality.json's
// "spaces": what Classic does not do. The wet follows the side of the input
// for as much as Spread lets in, Size moves the first reflection, the dry
// stays at unity on an insert; and what they must still do: decay as set,
// fold to mono, hold a freeze, and switch without what was there before.
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/reverb.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;
const char* const kNames[] = {"Classic", "Plate", "Chamber", "Room", "Hall"};

Config wet(int space, const Config& more = {}) {
    Config c = {{"space", static_cast<float>(space)}, {"mix", 100.0f}, {"predelay", 0.0f}};
    c.insert(c.end(), more.begin(), more.end());
    return c;
}

Chans impulse(Suite& s, const Config& c, float left, float right, double seconds) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(kFs, 128, 2);
    Chans x = measure::silence(kFs, seconds);
    x[0][0] = left;
    x[1][0] = right;
    return measure::render(*p, x);
}

double energy(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double e = 1e-300;
    for (std::size_t i = from; i < to && i < y.size(); ++i) e += static_cast<double>(y[i]) * y[i];
    return e;
}

double db(double power_ratio) { return 10.0 * std::log10(power_ratio); }

void side(Suite& s, int space) {
    const std::string name = kNames[space];
    const auto n = static_cast<std::size_t>(0.05 * kFs);
    for (int in = 0; in < 2; ++in) {
        const Chans y = impulse(s, wet(space), in == 0 ? 1.0f : 0.0f, in == 1 ? 1.0f : 0.0f, 1.0);
        const double lead = db(energy(y[in], 0, n) / energy(y[1 - in], 0, n));
        const double bar = s.bar("spaces.side_lead_db");
        s.check(name + (in == 0 ? ", left" : ", right") + std::string(" impulse: its own side over the other, first 50 ms"),
                lead, bar, lead >= bar, "dB", "at least the bar");
        // From 0.5 s on, the room has filled.
        s.check_le(name + (in == 0 ? ", left" : ", right") + std::string(" impulse: |balance| after 0.5 s"),
                   std::fabs(db(energy(y[0], n * 10, y[0].size()) / energy(y[1], n * 10, y[1].size()))),
                   s.bar("spaces.late_balance_db"), "dB");
    }
    // At 0 % the pan is out of the reverb: left and right give one answer.
    const Chans l = impulse(s, wet(space, {{"spread", 0.0f}}), 1.0f, 0.0f, 0.5);
    const Chans r = impulse(s, wet(space, {{"spread", 0.0f}}), 0.0f, 1.0f, 0.5);
    s.check(name + ", spread 0 %: a left and a right impulse give the same reverb", l == r ? 0.0 : 1.0, 0.0, l == r, "");
}

void centred(Suite& s, int space) {
    const std::string name = kNames[space];
    const Chans y = impulse(s, wet(space), 1.0f, 1.0f, 1.2);
    const std::size_t n = y[0].size();
    double lr = 0.0, fold = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        lr += static_cast<double>(y[0][i]) * y[1][i];
        const double m = 0.5 * (static_cast<double>(y[0][i]) + y[1][i]);
        fold += m * m;
    }
    const double el = energy(y[0], 0, n), er = energy(y[1], 0, n);
    s.check_le(name + ", centred impulse: |interchannel correlation|", std::fabs(lr / std::sqrt(el * er)),
               s.bar("reverb.tail_correlation"), "");
    s.check_le(name + ", centred impulse: level lost in the mono fold-down", db(0.5 * (el + er) / fold),
               s.bar("reverb.mono_fold_db"), "dB");
    const Chans c = impulse(s, wet(0), 1.0f, 1.0f, 1.2);
    s.check_le(name + ", centred impulse: |wet level against Classic|",
               std::fabs(db((el + er) / (energy(c[0], 0, n) + energy(c[1], 0, n)))), s.bar("spaces.level_db"), "dB");
}

// The first reflection, by the space's own table: 5.1 ms in the chamber at
// Size 100 %, 35 % of it at 0 %.
void size_moves_the_walls(Suite& s) {
    const std::pair<float, double> cases[] = {{0.0f, 5.1 * 0.35}, {100.0f, 5.1}};
    for (const auto& c : cases) {
        const Chans y = impulse(s, wet(reverb::kChamber, {{"size", c.first}}), 1.0f, 0.0f, 0.1);
        std::size_t at = 0;
        while (at < y[0].size() && std::fabs(y[0][at]) < 0.05f) ++at;
        const double want = std::round(c.second * 1e-3 * kFs);
        s.check("Chamber, size " + std::to_string(static_cast<int>(c.first)) + " %: first reflection, error",
                static_cast<double>(at) - want, 0.0, static_cast<double>(at) == want, "samples",
                "expected " + std::to_string(static_cast<long>(want)));
    }
}

void decay_as_set(Suite& s, int space) {
    const std::string name = kNames[space];
    const Chans l = impulse(s, wet(space, {{"decay", 1.0f}, {"high_ratio", 1.0f}}), 1.0f, 1.0f, 2.0);
    for (double hz : {500.0, 1000.0, 2000.0}) {
        s.check_le(name + ", decay 1 s, " + std::to_string(static_cast<int>(hz)) + " Hz band: |T30 - 1 s|",
                   std::fabs(measure::t30_seconds(l, kFs, hz) - 1.0), s.bar("spaces.t30_error_s"), "s");
    }
}

void freeze_holds(Suite& s, int space) {
    auto p = s.make();
    measure::apply(*p, wet(space, {{"motion", 100.0f}}));
    p->prepare(kFs, 128, 2);
    const auto at = static_cast<std::uint64_t>(1.0 * kFs);
    const std::uint32_t idx = measure::param_index(*p, "freeze");
    const Chans x = measure::concat({measure::noise(kFs, -12.0, 1.5, 8u), measure::silence(kFs, 6.5)});
    const Chans y = measure::render(*p, x, {{at, idx, 1.0f}});
    const auto sec = static_cast<std::size_t>(kFs);
    s.check_le(std::string(kNames[space]) + ", frozen, motion 100 %: |level over 6 to 8 s against 2 to 4 s|",
               std::fabs(db((energy(y[0], 6 * sec, 8 * sec) + energy(y[1], 6 * sec, 8 * sec)) /
                            (energy(y[0], 2 * sec, 4 * sec) + energy(y[1], 2 * sec, 4 * sec)))),
               s.bar("reverb.freeze_drift_db"), "dB");
}

void on_an_insert(Suite& s) {
    // Before the first reflection of a hall the output is the dry alone.
    const Chans x = measure::noise(kFs, -12.0, 0.01, 6u);
    auto p = s.make();
    measure::apply(*p, {{"space", 4.0f}, {"mix", 50.0f}, {"predelay", 20.0f}});
    p->prepare(kFs, 128, 2);
    const Chans y = measure::render(*p, x);
    s.check("Hall, mix 50 %: the dry is the input, bit for bit", y == x ? 0.0 : 1.0, 0.0, y == x, "");
}

// Each space starts empty: after a switch nothing of the tail is left, in
// the one left or in the one come back to.
void switching(Suite& s) {
    auto p = s.make();
    measure::apply(*p, wet(2, {{"decay", 5.0f}}));
    p->prepare(kFs, 128, 2);
    const std::uint32_t idx = measure::param_index(*p, "space");
    const Chans x = measure::concat({measure::noise(kFs, -12.0, 0.5, 3u), measure::silence(kFs, 1.5)});
    const auto at = [](double t) { return static_cast<std::uint64_t>(t * kFs); };
    const Chans y = measure::render(*p, x, {{at(0.7), idx, 0.0f}, {at(1.0), idx, 4.0f}, {at(1.3), idx, 2.0f}});
    s.check("Chamber's tail before the switch is there", measure::peak(y[0], at(0.6), at(0.7)), 1e-3,
            measure::peak(y[0], at(0.6), at(0.7)) > 1e-3, "linear", "at least the bar");
    s.check_le("after Chamber to Classic to Hall to Chamber on silence: what is left",
               measure::peak(y[0], at(0.72)), 1e-9, "linear");
}

}  // namespace

void reverb_spaces(Suite& s) {
    for (int space = 1; space <= 4; ++space) {
        side(s, space);
        centred(s, space);
        decay_as_set(s, space);
        // The network is one; under SONORA_DSP_QUICK one space stands for it.
        if (space == 2 || !measure::quick()) freeze_holds(s, space);
    }
    size_moves_the_walls(s);
    on_an_insert(s);
    switching(s);
    const Config hall = {{"space", 4.0f}, {"mix", 50.0f}, {"size", 100.0f}, {"decay", 1.5f}};
    measure::check_zipper(s, hall, ", Hall");
    measure::check_nonfinite(s, hall);
    measure::check_reset(s, hall);
    measure::check_denormals(s, hall);
    measure::check_cpu(s, hall, ", Hall");
}

}  // namespace sonora::native::suites
