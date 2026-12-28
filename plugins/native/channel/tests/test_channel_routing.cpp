// SPDX-License-Identifier: GPL-3.0-or-later
//
// Input, polarity and output; the order of dynamics and EQ; where the
// filters feed; and that no switch clicks.
#include <algorithm>
#include <cmath>

#include "fixture.h"

namespace ch_test {

using namespace sonora::native::channel;

namespace {

void gains_and_phase() {
    CHECK(std::fabs(gain_at({{kInput, 6.0f}}, 1000.0) - 6.0) < 0.01, "input");
    CHECK(std::fabs(gain_at({{kOutput, -9.0f}}, 1000.0) + 9.0) < 0.01, "output");
    const Signal x = sine(0.1, 500.0, -12.0), y = run({{kPhase, 1.0f}}, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, std::fabs(double(x[i]) + y[i]));
    CHECK(worst < 1e-6, "%.3g", worst);
}

// +12 dB at 600 Hz into or after a limiter at the tone's own level.
void order() {
    const Settings base = {{kCompIn, 1.0f},     {kCompThreshold, -20.0f}, {kCompRatio, 100.0f},
                           {kCompSoft, 0.0f},   {kCompFast, 1.0f},        {kLmfGain, 12.0f}};
    const Signal x = sine(2.0, 600.0, -20.0);
    Settings dyn_first = base, eq_first = base;
    dyn_first.push_back({kOrder, 0.0f});
    eq_first.push_back({kOrder, 1.0f});
    const double a = level_change_db(x, run(dyn_first, x)), b = level_change_db(x, run(eq_first, x));
    CHECK(std::fabs(a - 12.0) < 0.3, "DYN>EQ: %.2f", a);
    CHECK(b < 2.0 && b > -1.0, "EQ>DYN: %.2f", b);
}

// A 100 Hz tone over the threshold and a high pass two octaves and more up
// (-28 dB at 100 Hz, Q 0.707 at 500 Hz).
void filter_feed() {
    const Settings base = {{kCompIn, 1.0f},   {kCompThreshold, -30.0f}, {kCompRatio, 100.0f},
                           {kCompSoft, 0.0f}, {kCompFast, 1.0f},        {kHpfFreq, 500.0f}};
    const Signal x = sine(2.0, 100.0, -10.0);
    const auto change = [&](float feed) {
        Settings s = base;
        s.push_back({kFilterPos, feed});
        return level_change_db(x, run(s, x));
    };
    const double hp = gain_at({{kHpfFreq, 500.0f}}, 100.0);
    const double path = change(0.0f), eq = change(1.0f), key = change(2.0f);
    // Path: the compressor hears -38 dBFS and leaves it.
    CHECK(std::fabs(path - hp) < 0.3, "path: %.2f, filter %.2f", path, hp);
    // In the EQ: compressed by about 20 dB, then filtered.
    CHECK(eq < hp - 17.0, "EQ: %.2f", eq);
    // Key: the audio whole, and the compressor deaf to the low tone.
    CHECK(std::fabs(key) < 0.3, "key: %.2f", key);
}

// Every switch thrown in mid-signal: no step larger than a few of the tone's own.
void no_clicks() {
    const Settings busy = {{kCompIn, 1.0f},  {kGateIn, 1.0f},  {kCompThreshold, -18.0f}, {kHpfFreq, 200.0f},
                           {kLfGain, 9.0f},  {kLmfGain, 9.0f}, {kHfGain, 9.0f}};
    const std::uint32_t switches[] = {kPhase, kOrder, kFilterPos, kEqType,  kEqIn,  kHfBell,  kLfBell,
                                      kCompIn, kCompSoft, kGateIn, kGateMode, kLink, kExternalSc, kListen};
    const Signal x = sine(1.0, 100.0, -12.0);
    for (const std::uint32_t id : switches) {
        auto p = make(busy);
        const float to = p->param(id) >= 0.5f ? 0.0f : 1.0f;
        const Signal y = run(*p, x, 128, {{24000, id, to}});
        float steady = 0.0f, at_switch = 0.0f;
        for (std::size_t i = 12000; i < 23000; ++i) steady = std::max(steady, std::fabs(y[i] - y[i - 1]));
        for (std::size_t i = 36000; i < 47000; ++i) steady = std::max(steady, std::fabs(y[i] - y[i - 1]));
        for (std::size_t i = 23999; i < 26000; ++i) at_switch = std::max(at_switch, std::fabs(y[i] - y[i - 1]));
        // The fade itself adds up to a peak over its 3 ms.
        CHECK(at_switch < 2.0f * steady + 0.01f, "param %u: step %.4f against %.4f", id, at_switch, steady);
    }
}

void listen_is_not_printed() {
    const Signal x = sine(0.4, 100.0, -12.0);
    auto p = make({{kListen, 1.0f}, {kOutput, -6.0f}});
    Signal y(x.size(), 0.0f);
    sonora::native::Transport offline;
    offline.offline = true;
    for (std::size_t pos = 0; pos + 128 <= x.size(); pos += 128) {
        const float* in[1] = {x.data() + pos};
        float* out[1] = {y.data() + pos};
        p->process({in, out, nullptr, 1, 0, 128}, nullptr, 0, offline);
    }
    const double got = level_change_db(x, y);
    CHECK(std::fabs(got + 6.0) < 0.01, "offline with listen on: %.2f dB", got);
}

}  // namespace

void routing_tests() {
    gains_and_phase();
    order();
    filter_feed();
    no_clicks();
    listen_is_not_printed();
}

}  // namespace ch_test
