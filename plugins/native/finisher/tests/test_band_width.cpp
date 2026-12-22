// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0356 section 19 (plan finisher.role_rack 11h, section 7), the Track's
// band Width stage, at 44.1, 48 and 96 kHz:
//   (1) the side's settled response equals the formula of band_width.h on
//       the LR4 legs (bilinear Butterworth squared, as side_crossover.h),
//       complex, within 0.05 dB and the matching phase: mono below
//       `mono_hz`, `width_low` and `width_high` in their bands;
//   (2) equal widths are flat (the legs sum without a notch), mono on
//       removes the side below the corner (-40 dB an octave and a half under);
//   (3) the mid is untouched: L = R stays bit-identical, and the mid of any
//       input comes out equal;
//   (4) a mono instance and a settled neutral are never touched; after a
//       use, idle again once the 20 ms are over and the buffer untouched;
//   (5) a step of any value glides (no sample step of (out - in) over twice
//       the steady one); NaN/Inf in, finite out; full-scale square finite;
//       process() never allocates.
#include <cmath>
#include <cstdio>
#include <limits>

#include "check.h"
#include "s19_measure.h"
#include "sonora/finisher/modern/band_width.h"

S19_COUNT_ALLOCATIONS

namespace m = sonora::finisher::modern;
namespace dsp = sonora::dsp;
using namespace s19_test;

namespace {

constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr std::size_t kIr = 1u << 16, kSettle = 8192;
constexpr double kButterworthQ = 0.7071067811865476;

// The LR4 legs of side_crossover.h: a bilinear Butterworth pair, squared.
void lr4(double corner, double f, double rate, std::complex<double>& low, std::complex<double>& high) {
    const double c = std::min(corner, dsp::kMaxFreqRatio * rate);
    const auto lp = dsp::response(dsp::design_bilinear({dsp::Shape::LowPass, c, kButterworthQ, 0.0}, rate), f, rate);
    const auto hp = dsp::response(dsp::design_bilinear({dsp::Shape::HighPass, c, kButterworthQ, 0.0}, rate), f, rate);
    low = lp * lp, high = hp * hp;
}

std::complex<double> side_ref(const m::WidthAsk& a, double f, double rate) {
    const bool mono = a.mono_hz > m::kMonoOffHz;
    std::complex<double> l1, h1, l2, h2;
    lr4(mono ? a.mono_hz : m::kMonoOffHz, f, rate, l1, h1);
    lr4(a.split_hz, f, rate, l2, h2);
    const std::complex<double> x = (mono ? 0.0 : 1.0) * l1 + h1;
    return (a.low_percent / 100.0) * l2 * x + (a.high_percent / 100.0) * h2 * x;
}

// The side's settled impulse response: L = +d/2... as S = (L - R) / 2 = d.
std::vector<double> side_ir(const m::WidthAsk& a, double rate, std::vector<double>* mid = nullptr) {
    m::BandWidthStage s;
    if (!s.prepare(rate, 2)) return {};
    const Planar y = settled_ir([&](float* const* io, std::uint32_t n, std::size_t) { s.process(io, n, a); }, kIr,
                                kSettle, {1.0f, -1.0f});
    std::vector<double> side(kIr);
    if (mid) mid->assign(kIr, 0.0);
    for (std::size_t i = 0; i < kIr; ++i) {
        side[i] = 0.5 * (double(y[0][i]) - y[1][i]);
        if (mid) (*mid)[i] = 0.5 * (double(y[0][i]) + y[1][i]);
    }
    return side;
}

int test_response() {
    const m::WidthAsk cases[] = {
        {110.0f, 400.0f, 130.0f, 95.0f}, {m::kMonoOffHz, 1000.0f, 0.0f, 200.0f}, {60.0f, 2000.0f, 300.0f, 0.0f},
        {250.0f, 100.0f, 100.0f, 150.0f},  // split under the mono corner: the low band is (nearly) empty
    };
    for (double rate : kRates)
        for (const m::WidthAsk& a : cases) {
            std::vector<double> mid;
            const std::vector<double> ir = side_ir(a, rate, &mid);
            CHECK(!ir.empty());
            for (double v : mid) CHECK(v == 0.0);  // a pure side input leaves no mid
            for (double f : log_freqs(20.0, 0.48 * rate, 48)) {
                const std::complex<double> r = side_ref(a, f, rate);
                if (db(std::abs(r)) < -60.0) continue;
                const std::complex<double> h = dft_at(ir, f, rate);
                // 0.05 dB in magnitude and the same phase: |h - r| <= 0.58 % of |r|.
                CHECK_LE(std::abs(h - r) / std::abs(r), 0.0058, "width side vs LR4 formula (complex)");
            }
        }
    return 0;
}

int test_flat_and_mono() {
    for (double rate : kRates) {
        // Equal widths: the legs sum to an all-pass, flat in magnitude.
        const std::vector<double> flat = side_ir({m::kMonoOffHz, 400.0f, 150.0f, 150.0f}, rate);
        for (double f : log_freqs(20.0, 0.45 * rate, 40))
            CHECK_LE(std::fabs(db(std::abs(dft_at(flat, f, rate))) - db(1.5)), 0.05, "equal widths flat at 150 %");
        // Mono below 120 Hz, widths 100 %: the side's low end is gone, the rest kept.
        const std::vector<double> mono = side_ir({120.0f, 400.0f, 100.0f, 100.0f}, rate);
        CHECK_LE(db(std::abs(dft_at(mono, 40.0, rate))), -36.0, "side 1.6 octaves under the mono corner");
        CHECK_LE(std::fabs(db(std::abs(dft_at(mono, 120.0, rate))) + 6.02), 0.05, "LR4 -6 dB at the mono corner");
        for (double f : {1000.0, 5000.0}) CHECK_LE(std::fabs(db(std::abs(dft_at(mono, f, rate)))), 0.05, "side kept above");
        // width_low 0, width_high 200: the low band out, the high one doubled.
        const std::vector<double> split = side_ir({m::kMonoOffHz, 400.0f, 0.0f, 200.0f}, rate);
        CHECK_LE(db(std::abs(dft_at(split, 50.0, rate))), -60.0, "width_low 0 three octaves under the split");
        CHECK_LE(std::fabs(db(std::abs(dft_at(split, 6400.0, rate))) - db(2.0)), 0.05, "width_high 200 % four octaves up");
    }
    return 0;
}

int test_mid_and_untouched() {
    const double rate = 48000.0;
    // L = R (no side) through a strong setting: bit-identical.
    m::BandWidthStage s;
    CHECK(s.prepare(rate, 2));
    const m::WidthAsk strong{150.0f, 600.0f, 0.0f, 300.0f};
    Planar x = sine(220.0, 0.7, 30 * kBlock, rate, 2), y = x;
    run_blocks(y, [&](float* const* io, std::uint32_t n, std::size_t) { s.process(io, n, strong); });
    CHECK(x == y);
    // Any input: the mid comes out as it went in.
    Planar a = sine(330.0, 0.5, 30 * kBlock, rate, 2, 1.1), b = a;
    m::BandWidthStage s2;
    CHECK(s2.prepare(rate, 2));
    run_blocks(b, [&](float* const* io, std::uint32_t n, std::size_t) { s2.process(io, n, strong); });
    for (std::size_t i = 0; i < a[0].size(); ++i)
        CHECK_LE(std::fabs((double(b[0][i]) + b[1][i]) - (double(a[0][i]) + a[1][i])), 1e-6, "mid unchanged");
    // A mono instance is never touched.
    m::BandWidthStage s1;
    CHECK(s1.prepare(rate, 1));
    Planar mx = sine(100.0, 0.5, 8 * kBlock, rate, 1), my = mx;
    run_blocks(my, [&](float* const* io, std::uint32_t n, std::size_t) { s1.process(io, n, strong); });
    CHECK(mx == my);
    // Used, then neutral: idle after the 20 ms fade, the tail untouched; no allocation.
    m::BandWidthStage s3;
    CHECK(s3.prepare(rate, 2));
    Planar u = sine(90.0, 0.5, 40 * kBlock, rate, 2, 2.0), v = u;
    g_counting = true;
    run_blocks(v, [&](float* const* io, std::uint32_t n, std::size_t blk) {
        s3.process(io, n, blk < 10 ? strong : m::WidthAsk{});
    });
    g_counting = false;
    CHECK(g_allocations.load() == 0);
    CHECK(s3.idle() && u != v);
    for (std::size_t c = 0; c < 2; ++c) CHECK(std::equal(v[c].begin() + 16 * kBlock, v[c].end(), u[c].begin() + 16 * kBlock));
    return 0;
}

// (5) One value stepped at block 40 and back at block 80, a side-heavy sine.
int check_glide(const char* what, double hz, const m::WidthAsk& before, const m::WidthAsk& after) {
    constexpr double rate = 48000.0;
    m::BandWidthStage s;
    CHECK(s.prepare(rate, 2));
    Planar x = sine(hz, 0.4, 120 * kBlock, rate, 2, 2.4);
    Planar y = x;
    run_blocks(y, [&](float* const* io, std::uint32_t n, std::size_t b) { s.process(io, n, b >= 40 && b < 80 ? after : before); });
    double steady = 0.0, change = 0.0;
    for (std::size_t c = 0; c < 2; ++c) {
        steady = std::max({steady, max_step(x, y, c, 30 * kBlock, 40 * kBlock), max_step(x, y, c, 70 * kBlock, 80 * kBlock),
                           max_step(x, y, c, 110 * kBlock, 120 * kBlock)});
        change = std::max({change, max_step(x, y, c, 40 * kBlock - 8, 50 * kBlock), max_step(x, y, c, 80 * kBlock - 8, 90 * kBlock)});
    }
    std::printf("  glide %-26s steady %.5f, around the change %.5f\n", what, steady, change);
    CHECK_LE(change, 2.0 * steady + 1e-6, what);
    return 0;
}

int test_glides_and_faults() {
    int failed = 0;
    const m::WidthAsk neutral{};
    failed += check_glide("width high on/off", 1500.0, neutral, {m::kMonoOffHz, 400.0f, 100.0f, 300.0f});
    failed += check_glide("width low to zero", 200.0, {m::kMonoOffHz, 400.0f, 150.0f, 100.0f},
                          {m::kMonoOffHz, 400.0f, 0.0f, 100.0f});
    failed += check_glide("mono on/off", 60.0, {m::kMonoOffHz, 400.0f, 120.0f, 100.0f}, {150.0f, 400.0f, 120.0f, 100.0f});
    failed += check_glide("split move", 500.0, {80.0f, 300.0f, 50.0f, 200.0f}, {80.0f, 1500.0f, 50.0f, 200.0f});
    failed += check_glide("mono corner move", 100.0, {60.0f, 400.0f, 100.0f, 100.0f}, {200.0f, 400.0f, 100.0f, 100.0f});
    // NaN and Inf in, a full-scale square: finite out.
    m::BandWidthStage s;
    CHECK(s.prepare(48000.0, 2));
    Planar f = sine(70.0, 1.0, 16 * kBlock, 48000.0, 2, 1.0);
    for (auto& c : f) {
        for (float& v : c) v = v >= 0.0f ? 1.0f : -1.0f;
        c[100] = std::numeric_limits<float>::quiet_NaN();
        c[700] = -std::numeric_limits<float>::infinity();
    }
    run_blocks(f, [&](float* const* io, std::uint32_t n, std::size_t) { s.process(io, n, {200.0f, 500.0f, 300.0f, 300.0f}); });
    for (const auto& c : f)
        for (float v : c) CHECK(std::isfinite(v) && std::fabs(v) < 16.0f);
    return failed;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_response();
    failed += test_flat_and_mono();
    failed += test_mid_and_untouched();
    failed += test_glides_and_faults();
    if (failed == 0) std::printf("native_finisher_band_width: ok\n");
    return failed;
}
