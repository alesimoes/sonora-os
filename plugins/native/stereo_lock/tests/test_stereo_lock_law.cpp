// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's v2 law (ADR-0388): narrowing is proportional over the
// whole travel and bounded by MAX NARROW, the centring by its depth, ATTACK
// is the time it says, STRENGTH 0 is nothing, the mid is untouched, and a
// session saved before it runs the old law.
#include <cmath>
#include <cstring>
#include <string>

#include "band_corrector.h"
#include "band_tracker.h"
#include "fixture.h"
#include "narrow_law.h"
#include "sonora/native/state.h"
#include "sonora/native/stereo_lock.h"

namespace sl_test {

namespace {

using namespace sonora::native;
using namespace sonora::native::stereo_lock;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 32;

Ballistics ballistics(double attack_ms, double release_ms) {
    const auto coef = [](double ms) { return 1.0 - std::exp(-static_cast<double>(kBlock) / (ms * 1e-3 * kFs)); };
    return Ballistics{coef(attack_ms), coef(release_ms)};
}

// One band under the v2 law, `each` after every control update.
template <class Each>
void run_v2(BandCorrector& fix, const std::vector<double>& l, const std::vector<double>& r, const BandSettings& s,
            const V2Settings& v, const Ballistics& b, double window_ms, Each each) {
    BandTracker in;
    in.set_coefficient(BandTracker::coefficient(window_ms, kFs));
    for (std::size_t pos = 0; pos + kBlock <= l.size(); pos += kBlock) {
        fix.update_v2(in, s, v, b, kBlock);
        each(pos);
        for (std::uint32_t i = 0; i < kBlock; ++i) in.tick(l[pos + i], r[pos + i]);
    }
}

double narrowed_db(double rho, double target, double depth, double range_db) {
    const std::size_t n = static_cast<std::size_t>(4.0 * kFs);
    const std::vector<double> m = white(n, 201), s = white(n, 202);
    const double ks = std::sqrt((1.0 - rho) / (1.0 + rho));
    std::vector<double> l(n), r(n);
    for (std::size_t i = 0; i < n; ++i) {
        l[i] = 0.3 * (m[i] + ks * s[i]);
        r[i] = 0.3 * (m[i] - ks * s[i]);
    }
    BandCorrector fix;
    run_v2(fix, l, r, BandSettings{false, 3.0, target, 0.0, 0.5}, V2Settings{0.0, depth, range_db},
           ballistics(100.0, 300.0), 200.0, [](std::size_t) {});
    return 20.0 * std::log10(fix.side_gain());
}

void test_proportional() {
    for (double rho : {0.0, 0.3, 0.45}) {
        const double t = 0.5;
        // The side gain that brings rho to the target (ADR-0383 step 4).
        const double need = 10.0 * std::log10((1.0 - t) / (1.0 + t) * (1.0 + rho) / (1.0 - rho));
        for (double depth : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const double got = narrowed_db(rho, t, depth, 18.0);
            std::printf("  correlation %.2f, depth %3.0f %%: %.2f dB (asked %.2f)\n", rho, depth * 100.0, got, depth * need);
            CHECK(std::fabs(got - depth * need) <= 0.3, "correlation %.2f depth %.2f: %.2f dB, want %.2f", rho, depth, got,
                  depth * need);
        }
    }
    CHECK(narrowed_db(0.8, 0.5, 1.0, 18.0) == 0.0, "above the target nothing happens");
    const double capped = narrowed_db(0.0, 0.95, 1.0, 2.0);
    CHECK(capped >= -2.0 - 1e-9 && capped <= -1.9, "MAX NARROW 2 dB holds: %.3f", capped);
}

void test_wide_deadband() {
    CHECK(wide_deadband(0.5, 0.5) == 0.0 && wide_deadband(-0.3, 0.5) == 0.0, "inside: nothing");
    CHECK(wide_deadband(2.0, 0.5) == 2.0 && wide_deadband(-6.0, 0.5) == -6.0, "from 4 T: all of it");
    const double small = wide_deadband(0.8, 0.5);
    CHECK(small > 0.0 && small < 0.2 && soft_deadband(0.8, 0.5) > 0.4, "just over: eased in (%.3f), not switched", small);
    double prev = 0.0;
    for (int i = 1; i <= 3000; ++i) {
        const double y = wide_deadband(i * 0.001, 0.5);
        CHECK(y >= prev && y == -wide_deadband(-i * 0.001, 0.5), "monotonic and odd at %d", i);
        prev = y;
    }
}

void test_centring_depth() {
    const std::size_t n = static_cast<std::size_t>(4.0 * kFs);
    const std::vector<double> l = white(n, 211);
    std::vector<double> r(l);
    for (double& v : r) v *= 2.0;  // +6.02 dB: 3.01 dB a side is all of it
    for (double depth : {0.25, 0.5, 1.0}) {
        BandCorrector fix;
        run_v2(fix, l, r, BandSettings{true, 6.0, 0.0, 0.0, 0.5}, V2Settings{depth, 0.0, 0.0}, ballistics(100.0, 300.0),
               200.0, [](std::size_t) {});
        CHECK(std::fabs(fix.correction_db() - 3.01 * depth) <= 0.05, "centre depth %.2f: %.3f dB a side", depth,
              fix.correction_db());
    }
}

// LISTEN TIME 50 ms: 90 % of a step within 1.5 to 3.5 times the dial. The old
// law handed the last 0.25 dB, and so most of a small move, to the release.
void test_attack_time() {
    const std::size_t n = static_cast<std::size_t>(6.0 * kFs), on = static_cast<std::size_t>(1.0 * kFs);
    const std::vector<double> l = white(n, 221);
    std::vector<double> r(l);
    for (std::size_t i = on; i < n; ++i) r[i] *= std::pow(10.0, 2.0 / 20.0);
    for (double attack : {100.0, 300.0, 1000.0}) {
        BandCorrector fix;
        double at = -1.0;
        run_v2(fix, l, r, BandSettings{true, 6.0, 0.0, 0.0, 0.0}, V2Settings{1.0, 0.0, 0.0}, ballistics(attack, 5000.0),
               50.0, [&](std::size_t pos) {
                   if (at < 0.0 && fix.correction_db() >= 0.9) at = static_cast<double>(pos - on) / kFs * 1e3;
               });
        std::printf("  attack %.0f ms: 90 %% of a 1 dB move after %.0f ms\n", attack, at);
        CHECK(at >= 1.5 * attack && at <= 3.5 * attack, "attack %.0f ms reads %.0f ms", attack, at);
    }
}

Stereo wide(double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    std::vector<double> l = white(n, 231), r = white(n, 232);
    for (std::size_t i = 0; i < n; ++i) l[i] *= 0.3, r[i] *= 0.2;
    return to_stereo(l, r);
}

bool identical(const Stereo& a, const Stereo& b) {
    return std::memcmp(a.l.data(), b.l.data(), a.l.size() * sizeof(float)) == 0 &&
           std::memcmp(a.r.data(), b.r.data(), a.r.size() * sizeof(float)) == 0;
}

void test_strength_and_mid() {
    const Stereo in = wide(2.0);
    auto dry = make({{kMix, 0.0f}}, kFs);
    const Stereo sum = render(*dry, in);
    auto off = make({{kLaw, 1.0f}, {kStrength, 0.0f}}, kFs);
    CHECK(identical(render(*off, in), sum), "STRENGTH 0 is the bands' sum, bit for bit");
    Settings s = {{kLaw, 1.0f}};
    for (std::uint32_t b = 0; b < kBands; ++b) {
        s.push_back({band_param(b, kFieldBalance), 0.0f});
        s.push_back({band_v2_param(b, kFieldDepth), 100.0f});
    }
    auto narrow = make(s, kFs);
    const Stereo out = render(*narrow, in);
    double worst = 0.0;
    for (std::size_t i = 0; i < in.size(); ++i)
        worst = std::fmax(worst, std::fabs((double(out.l[i]) + out.r[i]) - (double(sum.l[i]) + sum.r[i])));
    CHECK(worst <= 1e-6, "the mid is not touched by the narrowing: %.3g", worst);
    CHECK(!identical(out, sum), "and it did narrow");
}

// A session stores only the values that were moved: the port defaults and a
// version 1 state are the old law (the goldens hold what that sounds like).
void test_old_sessions() {
    const Stereo in = wide(2.0);
    auto fresh = make({}, kFs);
    CHECK(fresh->param(kLaw) == static_cast<float>(kLawLegacy), "port default: the old law");
    const Stereo want = render(*fresh, in);
    auto old = make_stereo_lock();
    std::string why;
    CHECK(load_state(*old,
                     "{\"processor\": \"org.sonora.stereo_lock\", \"state_version\": 1, \"params\": {\"bypass\": 0, "
                     "\"mix\": 100, \"attack\": 80, \"b2_amount\": 60}}",
                     why),
          "%s", why.c_str());
    CHECK(old->param(kLaw) == static_cast<float>(kLawLegacy), "an old state: the old law");
    CHECK(old->prepare(kFs, 512, 2));
    CHECK(identical(render(*old, in), want), "and the same samples");
    // The old law reads none of what v2 added.
    Settings s = {{kStrength, 10.0f}};
    for (std::uint32_t b = 0; b < kBands; ++b) {
        s.push_back({band_v2_param(b, kFieldDepth), 100.0f});
        s.push_back({band_v2_param(b, kFieldAttack), 10.0f});
    }
    auto moved = make(s, kFs);
    CHECK(identical(render(*moved, in), want), "v2 values change nothing under it");
    auto now = make({{kLaw, 1.0f}}, kFs);
    CHECK(!identical(render(*now, in), want), "the new law is another sound");
}

}  // namespace

void law_tests() {
    test_wide_deadband();
    test_proportional();
    test_centring_depth();
    test_attack_time();
    test_strength_and_mid();
    test_old_sessions();
}

}  // namespace sl_test
