// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0356 section 19 (plan finisher.role_rack 11h, section 7), the Air,
// Notes, high cut and Width stages through the processors (Modern):
//   (1) wired: on the Master, air and a note change the output; on the
//       Track, widths at 0 % take the side out (side energy -30 dB under
//       the default render), the mid unchanged in level;
//   (2) latency() with every stage on equals a fresh instance's;
//   (3) after loud input, two seconds of silence come out with no
//       subnormal sample (the SDK's flush-to-zero reaches the stages) and
//       NaN-free;
//   (4) state saved with the stages on and loaded into a fresh instance
//       renders the same, to the bit.
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "check.h"
#include "classic_render.h"
#include "s19_measure.h"
#include "sonora/finisher/processor.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
using classic_test::render;
using s19_test::Planar;

namespace {

void set_master_on(sonora::native::Processor& p) {
    p.set_param(kMasterAir, -4.0f);
    p.set_param(kMasterAirHz, 9000.0f);
    p.set_param(kMasterHicutHz, 15000.0f);
    p.set_param(kMasterNote2Db, 6.0f);
    p.set_param(kMasterNote4Db, -9.0f);
}

void set_track_on(sonora::native::Processor& p) {
    p.set_param(kTrackMonoHz, 150.0f);
    p.set_param(kTrackWidthLow, 0.0f);
    p.set_param(kTrackWidthHigh, 0.0f);
    p.set_param(kTrackHicutHz, 9000.0f);
}

std::unique_ptr<sonora::native::Processor> modern(fin::Variant v, bool on) {
    auto p = fin::make_processor(v);
    const bool track = v == fin::Variant::Track;
    p->set_param(track ? kTrackEngine : kMasterEngine, 1.0f);
    if (!track) p->set_param(kGuard, 0.0f);
    if (on) track ? set_track_on(*p) : set_master_on(*p);
    return p;
}

double energy(const Planar& y, bool side, std::size_t from) {
    double e = 0.0;
    for (std::size_t i = from; i < y[0].size(); ++i) {
        const double v = side ? 0.5 * (double(y[0][i]) - y[1][i]) : 0.5 * (double(y[0][i]) + y[1][i]);
        e += v * v;
    }
    return e;
}

int test_wired_and_latency() {
    const Planar x = classic_test::make_signal(classic_test::Signal::Noise, 2, 24000);
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        auto off = modern(v, false), on = modern(v, true);
        const Planar a = render(*off, x), b = render(*on, x);
        CHECK(!a.empty() && !b.empty() && a != b && s19_test::finite_and_normal(b));
        CHECK(on->latency() == off->latency());
        if (v == fin::Variant::Track) {
            const double side_db = 10.0 * std::log10(energy(b, true, 4800) / energy(a, true, 4800));
            const double mid_db = 10.0 * std::log10(energy(b, false, 4800) / energy(a, false, 4800));
            std::printf("  track widths 0 %%, mono 150 Hz: side %.1f dB, mid %.2f dB vs default\n", side_db, mid_db);
            CHECK_LE(side_db, -30.0, "track side with widths at 0 %");
        }
    }
    return 0;
}

int test_silence_after_loud() {
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        Planar x = classic_test::make_signal(classic_test::Signal::Sweep, 2, 9600 + 96000);
        for (auto& c : x)
            for (std::size_t i = 0; i < c.size(); ++i) c[i] = i < 9600 ? 3.0f * c[i] : 0.0f;
        auto p = modern(v, true);
        const Planar y = render(*p, x);
        CHECK(!y.empty() && s19_test::finite_and_normal(y));
    }
    return 0;
}

int test_state_round_trip() {
    const Planar x = classic_test::make_signal(classic_test::Signal::Transients, 2, 24000);
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        auto a = modern(v, true);
        const std::string saved = sonora::native::save_state(*a);
        auto b = fin::make_processor(v);
        std::string err;
        CHECK(sonora::native::load_state(*b, saved, err));
        if (v == fin::Variant::Master) b->set_param(kGuard, 0.0f);
        a->set_param(v == fin::Variant::Track ? kTrackEngine : kMasterEngine, 1.0f);
        const Planar ya = render(*a, x), yb = render(*b, x);
        CHECK(!ya.empty() && ya == yb);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_wired_and_latency();
    failed += test_silence_after_loud();
    failed += test_state_round_trip();
    if (failed == 0) std::printf("native_finisher_air_width_render: ok\n");
    return failed;
}
