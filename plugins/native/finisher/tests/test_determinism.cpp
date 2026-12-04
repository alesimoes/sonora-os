// SPDX-License-Identifier: GPL-3.0-or-later
//
// Play equals bounce, and PDC is exact.
//   1. the declared latency is the measured one: with every amount at 0
//      the output is the input delayed by exactly latency() samples, for
//      both variants, both qualities, mono and stereo, at 44.1, 48 and
//      96 kHz;
//   2. with every stage engaged the output is bit-identical for any host
//      block size (the fixed hop grid, the 8-sample dynamics grid);
//   3. reset() returns to the state of a fresh instance;
//   4. silence in is exact silence out; in a pause the fast spectral gains
//      let go and the slow stages (air, width) hold what they had;
//   5. non-finite input never reaches the output;
//   6. a silent preroll of whole hops only delays the output: the work grid
//      restarts at the first sound after an idle history, so a host that ran
//      one more silent block before the programme hears the same thing.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

#include "check.h"
#include "fin_signals.h"

using namespace fin_test;

namespace {

fin::Params busy_params() {
    fin::Params p;
    p.depth = 1.0;
    p.range_db = 6.0;
    p.speed = 2.0;
    p.open = 1.0;
    p.dynamics = 1.0;
    p.width = 1.0;
    p.ambience = 0.5;
    p.balance = 1.0;
    p.profile = flat_profile();
    p.profile.dynamics.threshold_db = 2.0;
    p.profile.dynamics.ratio = 3.0;
    return p;
}

// A programme with something for every stage: muffled, leaning, narrow,
// with level steps.
Stereo busy_signal(double seconds, double rate = kFs) {
    Stereo x = pink_ms(seconds * rate / kFs, -20.0);
    muffle(x, 3000.0);
    for (std::size_t i = 0; i < x.l.size(); ++i) {
        const float k = (i / 12000) % 3 == 0 ? 2.5f : 1.0f;
        x.l[i] *= k;
        x.r[i] *= 0.7f * k;
    }
    return x;
}

int test_latency() {
    struct Case {
        fin::Variant variant;
        fin::Quality quality;
        const char* name;
    };
    const Case cases[] = {{fin::Variant::Master, fin::Quality::Live, "Master Live"},
                          {fin::Variant::Master, fin::Quality::High, "Master High"},
                          {fin::Variant::Track, fin::Quality::Live, "Track"}};
    for (const Case& c : cases) {
        for (double rate : {44100.0, 48000.0, 96000.0}) {
            for (std::uint32_t channels : {1u, 2u}) {
                fin::FinisherCore core;
                CHECK(core.prepare(rate, channels, c.quality, c.variant));
                core.set_params(quiet_params());
                const Stereo x = pink_ms(1.0, -6.0);
                Stereo y;
                run(core, x, y, [] { return 96u; });
                const std::size_t lat = core.latency();
                double worst = 0.0;
                for (std::size_t i = 0; i < x.l.size(); ++i) {
                    const double want = i >= lat ? x.l[i - lat] : 0.0;
                    worst = std::fmax(worst, std::fabs(static_cast<double>(y.l[i]) - want));
                }
                if (channels == 2) std::printf("%s, %.0f Hz: latency %zu samples, |out - delayed in| %.1e\n", c.name, rate, lat, worst);
                CHECK_LE(worst, 1e-6, "output against the input delayed by latency()");
            }
        }
    }
    fin::FinisherCore live, high, track;
    CHECK(live.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master) && live.latency() == 640);
    CHECK(high.prepare(kFs, 2, fin::Quality::High, fin::Variant::Master) && high.latency() == 1280);
    CHECK(track.prepare(kFs, 2, fin::Quality::High, fin::Variant::Track) && track.latency() == 256);
    return 0;
}

int test_block_independence() {
    const Stereo x = busy_signal(quick() ? 4.0 : 8.0);
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        for (std::uint32_t channels : {2u, 1u}) {
            fin::FinisherCore ref_core;
            CHECK(ref_core.prepare(kFs, channels, fin::Quality::Live, v));
            ref_core.set_params(busy_params());
            Stereo ref;
            run(ref_core, x, ref, [] { return 128u; });
            double moved = 0.0;
            for (double g : ref_core.mid_gains()) moved = std::fmax(moved, std::fabs(g));
            CHECK(moved > 1.0);  // the comparison is of a processor at work
            Rng rng(77);
            for (int pass = 0; pass < 3; ++pass) {
                fin::FinisherCore core;
                CHECK(core.prepare(kFs, channels, fin::Quality::Live, v));
                core.set_params(busy_params());
                Stereo y;
                const std::uint32_t fixed_block = pass == 0 ? 1u : 500u;
                run(core, x, y, [&] { return pass == 2 ? 1u + static_cast<std::uint32_t>(rng.next() % 700) : fixed_block; });
                for (std::size_t i = 0; i < x.l.size(); ++i) {
                    CHECK(y.l[i] == ref.l[i]);
                    if (channels == 2) CHECK(y.r[i] == ref.r[i]);
                }
            }
        }
    }
    return 0;
}

int test_reset() {
    const Stereo x = busy_signal(3.0);
    fin::FinisherCore fresh, used;
    CHECK(fresh.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    CHECK(used.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    fresh.set_params(busy_params());
    used.set_params(busy_params());
    Stereo a, b, scrap;
    run(used, busy_signal(2.0), scrap);
    used.reset();
    run(fresh, x, a);
    run(used, x, b);
    for (std::size_t i = 0; i < x.l.size(); ++i) CHECK(a.l[i] == b.l[i] && a.r[i] == b.r[i]);
    return 0;
}

int test_silence() {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    core.set_params(busy_params());
    Stereo y;
    const Stereo z(static_cast<std::size_t>(2.0 * kFs));
    run(core, z, y);
    for (std::size_t i = 0; i < y.l.size(); ++i) CHECK(y.l[i] == 0.0f && y.r[i] == 0.0f);
    for (double g : core.mid_gains()) CHECK(g == 0.0);
    // After programme, silence lets every spectral correction go.
    run(core, busy_signal(4.0), y);
    const double air = core.air().air_db();
    const fin::BandArray offsets = core.width().offsets();
    CHECK(air > 0.0);
    const Stereo pause(static_cast<std::size_t>(4.0 * kFs));
    run(core, pause, y);
    // The fast spectral gains let go; the slow stages hold what they had.
    for (double g : core.decider().gains()) CHECK(g == 0.0);
    // (Held from the first silent frame on: the last frames that still see
    // the programme's tail may move them by a few hundredths of a dB.)
    CHECK(std::fabs(core.air().air_db() - air) < 0.1);
    bool some_offset = false;
    for (std::uint32_t b = 0; b < fin::kBands; ++b) {
        CHECK(std::fabs(core.width().offsets()[b] - offsets[b]) < 0.1);
        some_offset = some_offset || std::fabs(offsets[b]) > 0.5;
    }
    CHECK(some_offset);  // there was something to hold
    const std::size_t tail = y.l.size() - 1000;
    for (std::size_t i = tail; i < y.l.size(); ++i) CHECK(y.l[i] == 0.0f && y.r[i] == 0.0f);
    return 0;
}

int test_nonfinite() {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    core.set_params(busy_params());
    Stereo x = busy_signal(2.0);
    for (std::size_t i = 20000; i < 20400; ++i) {
        x.l[i] = std::numeric_limits<float>::quiet_NaN();
        x.r[i] = (i & 1) ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity();
    }
    x.l[30000] = std::numeric_limits<float>::max();
    Stereo y;
    run(core, x, y);
    for (std::size_t i = 0; i < y.l.size(); ++i) CHECK(std::isfinite(y.l[i]) && std::isfinite(y.r[i]));
    for (double g : core.mid_gains()) CHECK(std::isfinite(g) && std::fabs(g) <= fin::kMaxTotalDb);
    return 0;
}

int test_silent_preroll() {
    const Stereo x = busy_signal(2.0);
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        for (std::uint32_t channels : {2u, 1u}) {
            fin::FinisherCore direct;
            CHECK(direct.prepare(kFs, channels, fin::Quality::Live, v));
            direct.set_params(busy_params());
            Stereo want;
            run(direct, x, want, [] { return 256u; });
            // 1, 2 and 3 hops: none a whole cycle of either variant's grid.
            for (std::uint32_t hops = 1; hops <= 3; ++hops) {
                fin::FinisherCore late;
                CHECK(late.prepare(kFs, channels, fin::Quality::Live, v));
                late.set_params(busy_params());
                const std::size_t pre = static_cast<std::size_t>(hops) * late.plan().geo.hop;
                Stereo xp(pre + x.l.size()), got;
                std::copy(x.l.begin(), x.l.end(), xp.l.begin() + static_cast<std::ptrdiff_t>(pre));
                std::copy(x.r.begin(), x.r.end(), xp.r.begin() + static_cast<std::ptrdiff_t>(pre));
                run(late, xp, got, [] { return 256u; });
                std::size_t bad = 0;
                for (std::size_t i = 0; i < x.l.size(); ++i)
                    if (got.l[pre + i] != want.l[i] || got.r[pre + i] != want.r[i]) ++bad;
                if (bad != 0)
                    std::printf("variant %d, %u ch, %u silent hop(s) first: %zu samples differ\n",
                                static_cast<int>(v), channels, hops, bad);
                CHECK(bad == 0);
            }
        }
    }
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_latency();
    r = r != 0 ? r : test_block_independence();
    r = r != 0 ? r : test_reset();
    r = r != 0 ? r : test_silence();
    r = r != 0 ? r : test_nonfinite();
    r = r != 0 ? r : test_silent_preroll();
    if (r == 0) std::printf("test_native_finisher_determinism: pass\n");
    return r;
}
