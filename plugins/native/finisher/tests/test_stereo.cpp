// SPDX-License-Identifier: GPL-3.0-or-later
//
// L/R balance and per-band Mid/Side width.
//   1. a mix leaning to one side is re-centred, by at most 3 dB, leaving
//      the dead zone's half dB; a centred mix is not touched at all;
//   2. a narrow mix has its Side lifted per band, by at most 3 dB, never
//      under 120 Hz; a too-wide one has it lowered; a mono one is left
//      exactly mono;
//   3. Ambience lifts the Side above 300 Hz by its own 2 dB at most;
//   4. the corrections settle and hold still;
//   5. the Track variant filters both channels alike: the image it is
//      given is the image it returns.
#include <cmath>
#include <cstdio>

#include "check.h"
#include "fin_signals.h"

using namespace fin_test;

namespace {

double seconds() { return quick() ? 12.0 : 24.0; }

double lr_db(const Stereo& x, std::size_t from) { return power_db(x.l, from) - power_db(x.r, from); }

int balance_case(double lean_db, double& correction, double& out_lean, double& spread) {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    fin::Params p = quiet_params();
    p.balance = 1.0;
    core.set_params(p);
    Stereo x = pink_ms(seconds(), -10.0);
    const float k = static_cast<float>(std::pow(10.0, -lean_db / 20.0));
    for (float& s : x.r) s *= k;
    Stereo y;
    Spread s;
    run(core, x, y, [&](std::size_t done) {
        if (done >= x.l.size() * 3 / 4) s.add(core.balance().correction_db());
    });
    correction = core.balance().correction_db();
    spread = s.width();
    out_lean = lr_db(y, x.l.size() * 3 / 4);
    CHECK_LE(std::fabs(correction), fin::kMaxBalanceDb, "balance correction inside its ceiling");
    return 0;
}

int test_balance() {
    double c = 0.0, lean = 0.0, spread = 0.0;
    CHECK(balance_case(2.0, c, lean, spread) == 0);
    std::printf("leans left 2 dB: correction %.2f dB (spread %.3f), output leans %.2f dB\n", c, spread, lean);
    CHECK(std::fabs(c - 1.5) < 0.3);  // all but the dead zone
    CHECK(std::fabs(lean) < 0.9);
    // What is left is the scatter of a 3 s power ratio on pink noise with an
    // independent Side (0.22 dB measured over the last 3 s of the quick
    // run); a correction that hunted would swing by the dead zone or more.
    CHECK_LE(spread, 0.4, "settled balance correction's spread");

    CHECK(balance_case(8.0, c, lean, spread) == 0);
    std::printf("leans left 8 dB: correction %.2f dB, output leans %.2f dB\n", c, lean);
    CHECK(c > 2.9 && c <= fin::kMaxBalanceDb);  // the ceiling, not the whole 8 dB
    CHECK(lean > 4.5 && lean < 5.5);

    CHECK(balance_case(-2.0, c, lean, spread) == 0);
    std::printf("leans right 2 dB: correction %.2f dB, output leans %.2f dB\n", c, lean);
    CHECK(std::fabs(c + 1.5) < 0.3);

    // Centred, with an independent Side: the 3 s L/R ratio of such a mix
    // wanders by a few tenths of a dB and may touch the 0.5 dB dead zone,
    // so the correction is tiny, not identically zero.
    CHECK(balance_case(0.0, c, lean, spread) == 0);
    std::printf("centred, wide: correction %.4f dB\n", c);
    CHECK_LE(std::fabs(c), 0.1, "centred mix: balance correction");

    // L = R: nothing to measure, nothing applied, exactly.
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    fin::Params p = quiet_params();
    p.balance = 1.0;
    core.set_params(p);
    Stereo mono = pink_ms(4.0, -12.0);
    mono.r = mono.l;
    Stereo y;
    run(core, mono, y);
    CHECK(core.balance().correction_db() == 0.0 && core.balance().gain_l() == 1.0 && core.balance().gain_r() == 1.0);
    const std::size_t lat = core.latency();
    for (std::size_t i = lat; i < mono.l.size(); ++i) CHECK(y.l[i] == y.r[i]);
    return 0;
}

struct Width {
    fin::BandArray off{};
    double width_db = 0.0, spread = 0.0, side_move_1k = 0.0, mid_move_1k = 0.0;
    bool mono_out = false;
};

int width_case(const Stereo& x, const fin::Params& p, fin::Variant variant, Width& w) {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, variant));
    core.set_params(p);
    Stereo y;
    Spread s;
    const std::uint32_t b1k = band_near(1000.0);
    run(core, x, y, [&](std::size_t done) {
        if (done >= x.l.size() * 3 / 4) s.add(core.width().offsets()[b1k]);
    });
    w.off = core.width().offsets();
    w.width_db = core.width().width_db();
    w.spread = s.width();
    const std::size_t from = x.l.size() * 3 / 4;
    w.side_move_1k = band_power_db(side_of(y), 1000.0, from) - band_power_db(side_of(x), 1000.0, from);
    w.mid_move_1k = band_power_db(mid_of(y), 1000.0, from) - band_power_db(mid_of(x), 1000.0, from);
    w.mono_out = true;
    for (std::size_t i = 0; i < y.l.size(); ++i) w.mono_out = w.mono_out && y.l[i] == y.r[i];
    for (double o : w.off) CHECK_LE(std::fabs(o), fin::kMaxSideDb, "side offset inside its ceiling");
    for (std::uint32_t b = 0; b < fin::kBands; ++b)
        if (core.centres()[b] < fin::kMonoSafeHz) CHECK_LE(w.off[b], 0.0, "no Side lift under 120 Hz");
    return 0;
}

int test_width() {
    fin::Params p = quiet_params();  // Side target: 12 dB under the Mid
    p.width = 1.0;
    Width w;
    CHECK(width_case(pink_ms(seconds(), -30.0), p, fin::Variant::Master, w) == 0);
    std::printf("narrow (Side -30 dB): width %.1f dB, 1 kHz offset %.2f dB (spread %.3f), Side moved %.2f dB, "
                "Mid %.2f dB\n",
                w.width_db, w.off[band_near(1000.0)], w.spread, w.side_move_1k, w.mid_move_1k);
    CHECK(std::fabs(w.width_db + 30.0) < 1.0);
    CHECK(w.off[band_near(1000.0)] > 2.9);  // wants 8.5 dB, gets the ceiling
    CHECK(w.off[band_near(60.0)] == 0.0);   // mono-safe low end
    CHECK(w.side_move_1k > 2.5 && w.side_move_1k < 3.3);
    CHECK(std::fabs(w.mid_move_1k) < 0.2);  // the Mid is not what moved
    CHECK_LE(w.spread, 0.1, "settled width offset's spread");

    CHECK(width_case(pink_ms(seconds(), -15.0), p, fin::Variant::Master, w) == 0);
    std::printf("slightly narrow (Side -15 dB): 1 kHz offset %.2f dB\n", w.off[band_near(1000.0)]);
    CHECK(std::fabs(w.off[band_near(1000.0)] - 1.0) < 0.4);  // half of (3 - 1 dead zone)

    CHECK(width_case(pink_ms(seconds(), 0.0), p, fin::Variant::Master, w) == 0);
    std::printf("too wide (Side 0 dB): 1 kHz offset %.2f dB, 60 Hz offset %.2f dB\n", w.off[band_near(1000.0)],
                w.off[band_near(60.0)]);
    CHECK(w.off[band_near(1000.0)] < -2.9);
    CHECK(w.off[band_near(60.0)] < -2.9);  // narrowing the low end is allowed

    // Mono in: no Side to lift, and none is made.
    Stereo mono = pink_ms(seconds() / 2.0, -12.0);
    mono.r = mono.l;
    CHECK(width_case(mono, p, fin::Variant::Master, w) == 0);
    for (double o : w.off) CHECK(o == 0.0);
    CHECK(w.mono_out);
    return 0;
}

int test_ambience() {
    fin::Params p = quiet_params();
    p.ambience = 1.0;
    Width w;
    CHECK(width_case(pink_ms(seconds(), -12.0), p, fin::Variant::Master, w) == 0);
    std::printf("ambience 100 %%: 1 kHz offset %.2f dB, 150 Hz offset %.2f dB, Side moved %.2f dB\n",
                w.off[band_near(1000.0)], w.off[band_near(150.0)], w.side_move_1k);
    CHECK(std::fabs(w.off[band_near(1000.0)] - fin::kMaxAmbienceDb) < 0.05);
    CHECK(w.off[band_near(150.0)] == 0.0);
    CHECK(w.side_move_1k > 1.6 && w.side_move_1k < 2.3);
    return 0;
}

// Track: one curve on both channels, so Mid and Side move together.
int test_track_keeps_the_image() {
    fin::Params p = quiet_params();
    p.depth = 1.0;
    p.width = 1.0;  // ignored by the variant
    Stereo x = pink_ms(seconds(), -6.0);
    shape_band(x, 1000.0, 1.5, 1.0);
    Width w;
    CHECK(width_case(x, p, fin::Variant::Track, w) == 0);
    std::printf("Track, +6 dB at 1 kHz: Mid moved %.2f dB, Side moved %.2f dB\n", w.mid_move_1k, w.side_move_1k);
    CHECK(w.mid_move_1k < -1.0);
    CHECK(std::fabs(w.mid_move_1k - w.side_move_1k) < 0.1);
    for (double o : w.off) CHECK(o == 0.0);
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_balance();
    r = r != 0 ? r : test_width();
    r = r != 0 ? r : test_ambience();
    r = r != 0 ? r : test_track_keeps_the_image();
    if (r == 0) std::printf("test_native_finisher_stereo: pass\n");
    return r;
}
