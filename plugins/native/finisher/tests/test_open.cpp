// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Opens the sound when it is muffled": the air shelf.
//   1. a muffled source (pink through a 2.5 kHz one-pole) reads as muffled,
//      gets air on top of the spectral lift, within the profile's ceiling,
//      and the lift holds still once settled;
//   2. a bright source gets none, exactly;
//   3. Open at 0, a profile without air, or limits that leave no high
//      range each switch it off;
//   4. the top of the applied curve never passes the total ceiling.
#include <cmath>
#include <cstdio>

#include "check.h"
#include "fin_signals.h"

using namespace fin_test;

namespace {

double seconds() { return quick() ? 10.0 : 20.0; }

struct Result {
    double air = 0.0, open = 0.0, top_gain = 0.0, top_spectral = 0.0, spread = 0.0, moved = 0.0;
};

int run_case(const Stereo& x, const fin::Params& p, Result& r) {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    core.set_params(p);
    Stereo y;
    Spread s;
    double worst = 0.0;
    run(core, x, y, [&](std::size_t done) {
        if (done >= x.l.size() * 3 / 4) s.add(core.air().air_db());
        for (double g : core.mid_gains()) worst = std::fmax(worst, std::fabs(g));
    });
    r.air = core.air().air_db();
    r.open = core.air().open_db();
    r.top_gain = core.mid_gains()[band_near(10000.0)];
    r.top_spectral = core.decider().gains()[band_near(10000.0)];
    r.spread = s.width();
    const std::size_t from = x.l.size() / 2;
    r.moved = (band_power_db(y.l, 10000.0, from) - band_power_db(y.l, 1000.0, from)) -
              (band_power_db(x.l, 10000.0, from) - band_power_db(x.l, 1000.0, from));
    CHECK_LE(worst, fin::kMaxTotalDb, "applied curve inside the total ceiling");
    CHECK_LE(core.air().air_db(), fin::kMaxAirDb, "air inside its ceiling");
    return 0;
}

fin::Params open_params() {
    fin::Params p = quiet_params();
    p.depth = 1.0;
    p.range_db = 3.0;
    p.open = 1.0;
    p.profile.air_max_db = 3.0;
    return p;
}

int test_muffled_is_opened() {
    Stereo x = pink_ms(seconds(), -12.0);
    muffle(x, 2500.0);
    Result r;
    CHECK(run_case(x, open_params(), r) == 0);
    std::printf("muffled: openness %.1f dB, air %.2f dB (spread %.3f), 10 kHz gain %.2f dB of which spectral %.2f, "
                "10 kHz against 1 kHz moved %.2f dB\n",
                r.open, r.air, r.spread, r.top_gain, r.top_spectral, r.moved);
    CHECK(r.open < -3.0);                    // it reads as muffled
    CHECK(r.air > 1.0 && r.air <= 3.0);      // and is opened, within the profile's air
    CHECK(r.top_gain > r.top_spectral + 1.0);  // beyond what the range alone gives
    CHECK_LE(r.spread, 0.3, "settled air's spread");
    CHECK(r.moved > 3.0);                    // audibly: the top came up against the mids
    return 0;
}

int test_bright_gets_none() {
    const auto n = static_cast<std::size_t>(seconds() * kFs);
    Stereo x(n);
    Rng rl(5), rr(6);
    for (std::size_t i = 0; i < n; ++i) {
        x.l[i] = static_cast<float>(0.1 * rl.white());
        x.r[i] = static_cast<float>(0.1 * rr.white());
    }
    Result r;
    CHECK(run_case(x, open_params(), r) == 0);
    std::printf("bright (white): openness %.1f dB, air %.3f dB\n", r.open, r.air);
    CHECK(r.open > 3.0);
    CHECK(r.air == 0.0);
    return 0;
}

int test_switched_off() {
    Stereo x = pink_ms(seconds() / 2.0, -12.0);
    muffle(x, 2500.0);
    Result r;
    fin::Params p = open_params();
    p.open = 0.0;
    CHECK(run_case(x, p, r) == 0);
    CHECK(r.air == 0.0);
    p = open_params();
    p.profile.air_max_db = 0.0;  // the bass profile
    CHECK(run_case(x, p, r) == 0);
    CHECK(r.air == 0.0);
    p = open_params();
    p.profile.high_hz = 5000.0;  // under two bands of high range left
    CHECK(run_case(x, p, r) == 0);
    CHECK(r.air == 0.0 && r.open == 0.0);
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_muffled_is_opened();
    r = r != 0 ? r : test_bright_gets_none();
    r = r != 0 ? r : test_switched_off();
    if (r == 0) std::printf("test_native_finisher_open: pass\n");
    return r;
}
