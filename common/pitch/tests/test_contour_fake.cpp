// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeContourShifter (ADR-0360 section 4): unit curves give the input back
// sample for sample, the gain curve is applied linearly between frames, the
// call is recorded, and curves the render cannot do are refused.
#include <cmath>

#include "sonora/pitch/contour_shifter.h"
#include "synth.h"

using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;
constexpr std::size_t kHop = 240;

PitchMarks marks_every(std::size_t step, std::size_t length) {
    PitchMarks m;
    m.rate = kRate;
    m.length = length;
    for (std::size_t p = 0; p < length; p += step) {
        m.positions.push_back(p);
        m.voiced.push_back(1);
    }
    return m;
}

Planar sine(std::size_t length) {
    Planar in(2, std::vector<float>(length));
    for (std::size_t i = 0; i < length; ++i) {
        in[0][i] = float(std::sin(0.03 * double(i)));
        in[1][i] = -in[0][i];
    }
    return in;
}

int test_unit_curves_are_identity() {
    const std::size_t length = 10007;  // not a multiple of the hop
    const Planar in = sine(length);
    FakeContourShifter fake;
    ContourShifter& shifter = fake;
    Planar out;
    std::string why;
    CHECK(shifter.render(in, kRate, marks_every(218, length), unit_curves(kRate, kHop, length), out,
                         why));
    CHECK(out == in);
    CHECK(fake.calls().size() == 1);
    CHECK(fake.calls()[0].channels == 2 && fake.calls()[0].frames == length);
    CHECK(fake.calls()[0].rate == kRate);
    CHECK(fake.calls()[0].marks == marks_every(218, length).size());
    return 0;
}

int test_gain_curve_is_applied() {
    const std::size_t length = kHop * 10;
    const Planar in(1, std::vector<float>(length, 1.0f));
    RenderCurves c = unit_curves(kRate, kHop, length);
    c.gain[4] = 0.5f;
    c.gain[5] = 0.5f;
    FakeContourShifter fake;
    Planar out;
    std::string why;
    CHECK(fake.render(in, kRate, marks_every(240, length), c, out, why));
    CHECK(out[0][3 * kHop] == 1.0f);
    CHECK(out[0][4 * kHop] == 0.5f && out[0][5 * kHop] == 0.5f);
    CHECK(std::fabs(out[0][3 * kHop + kHop / 2] - 0.75f) < 1e-6f);  // ramped, no step
    CHECK(out[0][7 * kHop] == 1.0f);
    CHECK(out[0].size() == length);
    return 0;
}

int test_refusals() {
    const std::size_t length = 4800;
    const Planar in = sine(length);
    const PitchMarks marks = marks_every(200, length);
    FakeContourShifter fake;
    Planar out;
    std::string why;

    RenderCurves wide = unit_curves(kRate, kHop, length);
    wide.pitch_ratio[3] = float(std::exp2(750.0 / 1200.0));
    CHECK(!fake.render(in, kRate, marks, wide, out, why));
    CHECK(why.find("700 cents") != std::string::npos);

    CHECK(!fake.render(in, kRate, marks, unit_curves(kRate, kHop, length - kHop), out, why));
    CHECK(why.find("do not cover") != std::string::npos);

    PitchMarks bad = marks;
    bad.positions.back() = length;
    CHECK(!fake.render(in, kRate, bad, unit_curves(kRate, kHop, length), out, why));

    fake.refuse_with("tune: refused by the test");
    CHECK(!fake.render(in, kRate, marks, unit_curves(kRate, kHop, length), out, why));
    CHECK(why == "tune: refused by the test");
    CHECK(out.empty());
    CHECK(fake.calls().empty());
    return 0;
}

}  // namespace

int main() {
    if (int r = test_unit_curves_are_identity()) return r;
    if (int r = test_gain_curve_is_applied()) return r;
    if (int r = test_refusals()) return r;
    std::puts("pitch_contour_fake ok");
    return 0;
}
