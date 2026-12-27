// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's SOLO and MONITOR (ADR-0388): a soloed band is that band,
// Mid and Side are the output's, Removed is what the unit took out, and
// moving between them does not click.
#include <cmath>

#include "fixture.h"
#include "sonora/native/stereo_lock.h"

namespace sl_test {

namespace {

using namespace sonora::native;
using namespace sonora::native::stereo_lock;

constexpr double kFs = 48000.0;

Stereo wide(double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    std::vector<double> l = white(n, 301), r = white(n, 302);
    for (std::size_t i = 0; i < n; ++i) l[i] *= 0.3, r[i] *= 0.15;
    return to_stereo(l, r);
}

Stereo with(const Settings& extra, const Stereo& in) {
    Settings s = {{kLaw, 1.0f}};
    s.insert(s.end(), extra.begin(), extra.end());
    auto p = make(s, kFs);
    return render(*p, in);
}

void test_solo() {
    const Stereo in = wide(1.0);
    const Stereo out = with({{kStrength, 0.0f}, {band_v2_param(2, kFieldSolo), 1.0f}}, in);
    const std::vector<double> want = band_of(std::vector<double>(in.l.begin(), in.l.end()), kFs, 2);
    double worst = 0.0;
    for (std::size_t i = 0; i < want.size(); ++i) worst = std::fmax(worst, std::fabs(out.l[i] - want[i]));
    CHECK(worst <= 1e-6, "band 3 soloed is band 3: %.3g", worst);
}

void test_monitor() {
    const Stereo in = wide(1.5);
    const Stereo dry = with({{kMix, 0.0f}}, in), out = with({}, in);
    const auto listen = [&](Monitor m) { return with({{kMonitor, static_cast<float>(m)}}, in); };
    const Stereo mid = listen(kMonitorMid), side = listen(kMonitorSide), gone = listen(kMonitorRemoved);
    double m = 0.0, s = 0.0, g = 0.0, loudest = 0.0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        m = std::fmax(m, std::fabs(mid.l[i] - 0.5 * (double(out.l[i]) + out.r[i])) + std::fabs(double(mid.l[i]) - mid.r[i]));
        s = std::fmax(s, std::fabs(side.l[i] - 0.5 * (double(out.l[i]) - out.r[i])) + std::fabs(double(side.l[i]) - side.r[i]));
        g = std::fmax(g, std::fabs(double(dry.l[i]) - out.l[i] - gone.l[i]) + std::fabs(double(dry.r[i]) - out.r[i] - gone.r[i]));
        loudest = std::fmax(loudest, std::fabs(gone.r[i]));
    }
    CHECK(m <= 1e-6 && s <= 1e-6, "Mid %.3g and Side %.3g are the output's, on both sides", m, s);
    CHECK(g <= 1e-6 && loudest > 1e-3, "Removed plus the output is the bands' sum: %.3g (peak %.3g)", g, loudest);
}

void test_no_click() {
    const auto n = static_cast<std::size_t>(2.0 * kFs);
    std::vector<double> l(n), r(n);
    for (std::size_t i = 0; i < n; ++i) {
        l[i] = 0.4 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / kFs);
        r[i] = 0.2 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / kFs + 1.0);
    }
    const Stereo in = to_stereo(l, r);
    // The last two inside one fade.
    const std::vector<Ev> ev = {{20011, kMonitor, 1.0f}, {30013, kMonitor, 3.0f}, {40009, kMonitor, 0.0f},
                                {50021, band_v2_param(2, kFieldSolo), 1.0f}, {60013, band_v2_param(4, kFieldSolo), 1.0f},
                                {60113, band_v2_param(2, kFieldSolo), 0.0f}, {60213, kMonitor, 2.0f}};
    auto p = make({{kLaw, 1.0f}}, kFs);
    long allocations = 0;
    const Stereo out = render(*p, in, ev, 100, &allocations);
    CHECK(allocations == 0, "no heap call in process(): %ld", allocations);
    double step_in = 0.0, step_out = 0.0;
    for (std::size_t i = 9601; i < n; ++i) {
        step_in = std::fmax(step_in, std::fabs(double(in.l[i]) - in.l[i - 1]));
        step_out = std::fmax(step_out, std::fmax(std::fabs(double(out.l[i]) - out.l[i - 1]), std::fabs(double(out.r[i]) - out.r[i - 1])));
    }
    CHECK(step_out <= 1.5 * step_in, "no step: %.4f against the signal's own %.4f", step_out, step_in);
}

}  // namespace

void monitor_tests() {
    test_solo();
    test_monitor();
    test_no_click();
}

}  // namespace sl_test
