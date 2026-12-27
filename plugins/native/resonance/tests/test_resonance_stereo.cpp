// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Resonance, the stereo modes and what the panel reads (ADR-0397
// sections 4 and 5).
#include <algorithm>
#include <cmath>

#include "fixture.h"
#include "sonora/native/processor_base.h"

namespace rs_test {

using namespace sonora::native;
using namespace sonora::native::resonance;

namespace {

constexpr auto kSecond = static_cast<std::size_t>(kFs);

std::vector<float> mid(const Stereo& s) {
    std::vector<float> m(s.l.size());
    for (std::size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (s.l[i] + s.r[i]);
    return m;
}
std::vector<float> side(const Stereo& s) {
    std::vector<float> d(s.l.size());
    for (std::size_t i = 0; i < d.size(); ++i) d[i] = 0.5f * (s.l[i] - s.r[i]);
    return d;
}

// Noise in the mid and in the side, a tone at 5 kHz in one of them.
Stereo tone_in(bool in_side) {
    const std::size_t n = 2 * kSecond;
    const Signal t = tone(n, 5000.0, 0.05);
    const Signal m = mix(white(n, 31), 0.05, t, in_side ? 0.0 : 1.0), s = mix(white(n, 32), 0.05, t, in_side ? 1.0 : 0.0);
    return stereo(mix(m, 1.0, s, 1.0), mix(m, 1.0, s, -1.0));
}

double tone_change(const std::vector<float>& in, const std::vector<float>& out) {
    return level_db(out, 4970.0, 5030.0, kSecond / 2) - level_db(in, 4970.0, 5030.0, kSecond / 2);
}

void mid_and_side_apart() {
    const Stereo x = tone_in(true);
    const Stereo linked = run({}, x), ms = run({{kMode, 1.0f}}, x), mid_only = run({{kMode, 2.0f}}, x),
                 side_only = run({{kMode, 3.0f}}, x);
    CHECK(tone_change(side(x), side(linked)) < -4.0);
    CHECK(tone_change(side(x), side(ms)) < -5.0 && std::fabs(tone_change(mid(x), mid(ms))) < 0.5);
    // A lane that is not asked for is bit-close to its input, at any frequency.
    CHECK(worst_difference(mid(x), mid(side_only)) < 1e-6 && tone_change(side(x), side(side_only)) < -5.0);
    CHECK(worst_difference(side(x), side(mid_only)) < 1e-6);
    const Stereo c = tone_in(false);
    CHECK(tone_change(mid(c), mid(run({{kMode, 2.0f}}, c))) < -5.0);
}

// Linked: one gain for both channels, so the image does not move.
void linked_keeps_the_image() {
    const Signal a = mix(white(2 * kSecond, 33), 0.1, tone(2 * kSecond, 5000.0, 0.1), 1.0);
    const Stereo y = run({}, stereo(a, mix(a, 0.5, a, 0.0)));
    double worst = 0.0;
    for (std::size_t i = 0; i < y.l.size(); ++i) worst = std::max(worst, std::fabs(0.5 * y.l[i] - static_cast<double>(y.r[i])));
    CHECK(worst < 1e-6, "%.3g", worst);
}

// One channel sounds as the same signal on both, whatever the mode says.
void one_channel() {
    const Signal a = mix(white(kSecond, 35), 0.1, tone(kSecond, 5000.0, 0.1), 1.0);
    Stereo m = both(a);
    m.r.clear();
    CHECK(worst_difference(run({}, m).l, run({}, both(a)).l) < 1e-6);
    CHECK(worst_difference(run({{kMode, 1.0f}}, m).l, run({}, m).l) == 0.0);
}

void panel_readings() {
    auto p = make({{kMode, 3.0f}, {kDepth, 100.0f}});
    auto* base = dynamic_cast<ProcessorBase*>(p.get());
    CHECK(base != nullptr);
    if (base == nullptr) return;
    // Read while the tone still sounds: feed it without the render's tail.
    const Stereo x = tone_in(true);
    std::vector<float> l(128), r(128);
    float* out[2] = {l.data(), r.data()};
    for (std::size_t pos = 0; pos + 128 <= x.l.size(); pos += 128) {
        const float* in[2] = {x.l.data() + pos, x.r.data() + pos};
        p->process(AudioBuffers{in, out, nullptr, 2, 0, 128}, nullptr, 0, Transport{});
    }
    sonora::plugin::TelemetrySnapshot s;
    CHECK(base->telemetry().read(s));
    CHECK(s.meters[kMeterGr] > 5.0f && s.meters[kMeterGr] <= 9.01f, "%.2f", static_cast<double>(s.meters[kMeterGr]));
    CHECK(s.curve_points[kCurveReduction] == kCurvePoints && s.curve_points[kCurveSide] == kCurvePoints);
    std::uint32_t deepest = 0;
    for (std::uint32_t i = 0; i < kCurvePoints; ++i) {
        if (s.curves[kCurveSide][i] < s.curves[kCurveSide][deepest]) deepest = i;
        CHECK(s.curves[kCurveReduction][i] == 0.0f);
    }
    const double hz = 20.0 * std::pow(1000.0, static_cast<double>(deepest) / (kCurvePoints - 1));
    CHECK(hz > 4600.0 && hz < 5400.0, "%.0f Hz", hz);
    CHECK(base->telemetry().block().rejected.load() == 0);

    // Linked has one curve: the side's is withdrawn, not left standing.
    auto q = make({});
    render(*q, x);
    CHECK(dynamic_cast<ProcessorBase*>(q.get())->telemetry().read(s) && s.curve_points[kCurveSide] == 0);
}

}  // namespace

void stereo_tests() {
    mid_and_side_apart();
    linked_keeps_the_image();
    one_channel();
    panel_readings();
}

}  // namespace rs_test
