// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's spectra (ADR-0419): what a point of the curve means,
// checked on signals whose answer is known, and that every slot is averaged
// over the same windows. Sample-count driven, no clock.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/spectral_match/band_curve.h"

using namespace sonora::spectral_match;

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what.c_str()), ++g_fail;
}

constexpr double kPi = 3.14159265358979323846;

// xorshift64*: the same bytes on every compiler.
struct Rng {
    std::uint64_t s = 0x9e3779b97f4a7c15ull;
    double next() {
        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return double((s * 0x2545f4914f6cdd1dull) >> 11) / 4503599627370496.0 - 1.0;
    }
};

struct Stereo {
    std::vector<float> l, r;
};

Stereo silence(std::size_t n) { return {std::vector<float>(n, 0.0f), std::vector<float>(n, 0.0f)}; }

std::vector<float> tone(double hz, double rate, std::size_t n, double amplitude) {
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = float(amplitude * std::sin(2.0 * kPi * hz * double(i) / rate));
    return x;
}

CurveAverager averager(double rate, const std::vector<Stereo>& slots) {
    CurveAverager a;
    check(a.prepare(rate, std::uint32_t(slots.size())), "prepared");
    return a;
}

void feed(CurveAverager& a, const std::vector<Stereo>& slots) {
    std::vector<const float*> planes;
    for (const Stereo& s : slots) planes.push_back(s.l.data()), planes.push_back(s.r.data());
    a.push(planes.data(), std::uint32_t(slots.size()), slots[0].l.size());
}

Curve curve_of(double rate, const Stereo& x) {
    CurveAverager a = averager(rate, {x});
    feed(a, {x});
    check(a.windows() > 0, "measured");
    return a.mean(0);
}

void test_grid() {
    check(std::fabs(curve_hz(0) - 30.0) < 1e-9 && std::fabs(curve_hz(kCurvePoints - 1) - 15360.0) < 1e-6,
          "the grid runs from 30 Hz to 15.36 kHz");
    CurveAverager a;
    check(!a.prepare(22050.0, 1), "a rate the grid does not fit is refused");
    check(!a.prepare(48000.0, 0), "no slot is refused");
    check(a.prepare(44100.0, 2) && !a.set_gate(1, 2) && !a.set_gate(2, 1) && a.set_gate(0, 2), "the gate's slots");
}

// P. Kellet's economy-of-means pink filter, refined form: within 0.05 dB of
// -3 dB an octave above 9 Hz at 44.1 kHz.
std::vector<float> pink(std::size_t n, std::uint64_t seed) {
    Rng rng;
    rng.s ^= seed;
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    std::vector<float> x(n);
    for (float& v : x) {
        const double w = rng.next();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        v = float(0.1 * (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362));
        b6 = w * 0.115926;
    }
    return x;
}

void test_pink_is_flat() {
    const std::size_t n = 44100 * 40;
    const Curve db = curve_db(curve_of(44100.0, {pink(n, 1), pink(n, 2)}));
    const double level = match_level_db(db);
    double worst = 0.0;
    for (const double v : db) worst = std::max(worst, std::fabs(v - level));
    check(worst < 1.0, "pink noise is flat, worst " + std::to_string(worst) + " dB");
}

void test_tone_lands_on_its_point() {
    const double rate = 48000.0;
    for (const std::size_t p : {std::size_t{1}, std::size_t{100}}) {   // 31.8 Hz and 9.7 kHz
        const double hz = curve_hz(p);
        Stereo x = silence(kCurveFft * 4);
        x.l = tone(hz, rate, x.l.size(), 0.5);
        const Curve db = curve_db(curve_of(rate, x));
        const double want = 10.0 * std::log10(0.5 * 0.5 / 2.0);
        const std::string at = std::to_string(hz) + " Hz";
        check(std::fabs(db[p] - want) < 1.0, at + " reads its power, " + std::to_string(db[p] - want) + " dB off");
        const double top = *std::max_element(db.begin(), db.end());
        check(db[p] > top - 0.2, at + " peaks at its own point");
        check(db[p + 7] < db[p] - 20.0, at + " leaves the points above alone");
    }
}

// The owner's hard-panned guitars: one side alone counts as much as the
// other, and sides that cancel in mono count in full.
void test_no_mono_sum() {
    const double rate = 48000.0;
    const std::size_t n = kCurveFft * 3;
    const std::vector<float> t = tone(1000.0, rate, n, 0.5);
    std::vector<float> minus = t;
    for (float& v : minus) v = -v;
    const std::vector<float> none(n, 0.0f);
    std::size_t p = 0;
    while (curve_hz(p + 1) <= 1000.0) ++p;
    const double left = curve_of(rate, {t, none})[p];
    const double right = curve_of(rate, {none, t})[p];
    const double both = curve_of(rate, {t, t})[p];
    const double opposed = curve_of(rate, {t, minus})[p];
    check(left > 0.0 && std::fabs(left / right - 1.0) < 1e-6, "left only equals right only");
    check(std::fabs(both / left - 2.0) < 1e-6, "both sides are twice one");
    check(std::fabs(opposed / both - 1.0) < 1e-6, "out of phase does not cancel");
}

// The same music at two rates: 1/24-octave sines from 20 Hz up.
Stereo chord(double rate, double seconds) {
    const std::size_t n = std::size_t(rate * seconds);
    std::vector<double> sum(n, 0.0);
    Rng rng;
    for (double hz = 20.0; hz < 18000.0; hz *= std::exp2(1.0 / 24.0)) {
        std::complex<double> z = std::polar(0.02, kPi * rng.next());
        const std::complex<double> step = std::polar(1.0, 2.0 * kPi * hz / rate);
        for (double& v : sum) v += z.imag(), z *= step;
    }
    Stereo x;
    for (const double v : sum) x.l.push_back(float(v));
    x.r = x.l;
    return x;
}

void test_rate_does_not_matter() {
    const Curve a = curve_db(curve_of(44100.0, chord(44100.0, 20.0)));
    const Curve b = curve_db(curve_of(48000.0, chord(48000.0, 20.0)));
    double worst = 0.0;
    for (std::size_t i = 0; i < kCurvePoints; ++i) worst = std::max(worst, std::fabs(a[i] - b[i]));
    check(worst < 0.3, "44.1 and 48 kHz agree, worst " + std::to_string(worst) + " dB");
}

// Loud for four windows, then under the gate: the quiet part counts for no
// slot, even one that is loud there.
void test_gate_is_shared() {
    const double rate = 48000.0;
    const std::size_t loud = kCurveFft * 4;
    const std::size_t n = loud * 2;
    Stereo gate = silence(n), other = silence(n);
    gate.l = tone(1000.0, rate, n, 0.25);
    for (std::size_t i = loud; i < n; ++i) gate.l[i] *= 1e-5f;
    other.r = tone(1000.0, rate, n, 0.25);

    CurveAverager whole = averager(rate, {gate, other});
    feed(whole, {gate, other});
    // 7 whole windows are loud; the 8th begins loud and is audible too.
    check(whole.windows() == 8, "windows under -70 dBFS are skipped: " + std::to_string(whole.windows()));
    // Averaged over the same 8 windows, `other` is at its full level and
    // `gate` is short of its 8th's quiet half.
    std::size_t p = 0;
    while (curve_hz(p + 1) <= 1000.0) ++p;
    check(whole.mean(0)[p] < whole.mean(1)[p] && whole.mean(0)[p] > 0.8 * whole.mean(1)[p],
          "both slots divide by the same windows");

    CurveAverager on_other = averager(rate, {gate, other});
    check(on_other.set_gate(1, 1), "gated on the second slot");
    feed(on_other, {gate, other});
    check(on_other.windows() == 15, "the gate's slot decides: " + std::to_string(on_other.windows()));
}

void test_break_and_reset() {
    const double rate = 48000.0;
    Stereo x = silence(kCurveFft - 1);
    x.l = tone(1000.0, rate, x.l.size(), 0.5);
    CurveAverager a = averager(rate, {x});
    feed(a, {x});
    a.break_stream();
    feed(a, {x});
    check(a.windows() == 0, "a window never spans a break");
    a.break_stream();
    feed(a, {x});
    feed(a, {x});
    check(a.windows() == 2, "it goes on after one");
    a.reset();
    check(a.windows() == 0 && a.mean(0) == Curve{}, "reset clears the averages");

    Stereo bad = silence(kCurveFft);
    bad.l = tone(1000.0, rate, kCurveFft, 0.5);
    bad.l[77] = std::nanf("");
    feed(a, {bad});
    check(a.windows() == 0, "a window with a NaN is skipped");
}

}  // namespace

int main() {
    test_grid();
    test_pink_is_flat();
    test_tone_lands_on_its_point();
    test_no_mono_sum();
    test_rate_does_not_matter();
    test_gate_is_shared();
    test_break_and_reset();
    if (g_fail != 0) return 1;
    std::puts("band curve: ok");
    return 0;
}
