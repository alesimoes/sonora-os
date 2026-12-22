// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Tone stage alone (ADR-0356 section 17; plan
// finisher.role_rack 11e), the seed's numbers forced on:
//   - the seed's `tone_curve` and the parser's rules (9: `on` refused
//     without a class D figure);
//   (1) the response, measured with sines at 44.1, 48 and 96 kHz: at -100,
//       100 Hz +0.6..+1.6 dB, 1 kHz +-0.3, 10 kHz -5.5..-6.5; mirrored at
//       +100; (d) the bell's spill at 30, 40 and 50 Hz stays <= +1.0 dB;
//   (2) monotone in `tilt` at 10 kHz and 100 Hz, 21 points;
//   (3) at 0 the stage does not write the buffer (bit-identical), also
//       after a use; gated, any `tilt` is the identity;
//   (8) the click bound: a step of `tilt` (on, off, and tilt to tilt, review
//       note b) glides the coefficients over 20 ms; no sample step of
//       (out - in) around the change above twice the steady one;
//   (10) process() never allocates; mono and stereo; non-finite input.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/finisher/modern/tone.h"
#include "sonora/json/json.h"

namespace {
std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (g_counting.load(std::memory_order_relaxed)) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace m = sonora::finisher::modern;
namespace fin = sonora::finisher;

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kBlock = 256;
constexpr double kPi = 3.14159265358979323846;
using Planar = std::vector<std::vector<float>>;

m::ToneCurve curve_on() {
    m::ToneCurve c = m::seed_tone_curve(fin::Variant::Master);
    c.gated = false;
    return c;
}

Planar sine(double hz, double amp, std::size_t n, double rate = kRate, std::uint32_t channels = 2) {
    Planar x(channels, std::vector<float>(n));
    for (auto& c : x)
        for (std::size_t i = 0; i < n; ++i) c[i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / rate));
    return x;
}

// Runs the stage over x in place, in blocks; tilts[b] is block b's `tilt`.
void run_in_place(m::ToneStage& s, Planar& x, const std::vector<float>& tilts) {
    const std::size_t n = x[0].size();
    for (std::size_t at = 0, b = 0; at < n; at += kBlock, ++b) {
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - at));
        float* io[2] = {x[0].data() + at, x[x.size() > 1 ? 1 : 0].data() + at};
        s.process(io, frames, tilts[std::min(b, tilts.size() - 1)]);
    }
}

Planar run(m::ToneStage& s, Planar x, const std::vector<float>& tilts) {
    run_in_place(s, x, tilts);
    return x;
}

bool all_finite(const Planar& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v)) return false;
    return true;
}

// Steady gain in dB of the stage at `tilt` for a sine at hz (the last half
// of one second: the 20 ms glide and the sections' transients are long gone).
double response_db(double hz, float tilt, double rate) {
    m::ToneStage s;
    if (!s.prepare(curve_on(), rate, 1)) return 1e9;
    const auto n = static_cast<std::size_t>(rate);
    const Planar x = sine(hz, 0.25, n, rate, 1);
    const Planar y = run(s, x, {tilt});
    double ex = 0.0, ey = 0.0;
    for (std::size_t i = n / 2; i < n; ++i) ex += double(x[0][i]) * x[0][i], ey += double(y[0][i]) * y[0][i];
    return 10.0 * std::log10(ey / ex);
}

int test_seed_curve() {
    const m::ToneCurve& c = m::seed_tone_curve(fin::Variant::Master);
    std::printf("  seed tone_curve: present %d, %s, shelf %.0f Hz Q %.3f %.3f dB/%%, bell %.0f Hz Q %.2f %.3f dB/%%\n",
                c.present, c.gated ? "gated" : "on", c.shelf_hz, c.shelf_q, c.shelf_db_per_pct, c.bell_hz, c.bell_q,
                c.bell_db_per_pct);
    CHECK(c.present && c.shelf_hz == 4500.0 && c.shelf_q == 0.707 && c.shelf_db_per_pct == 0.06);
    CHECK(c.bell_hz == 80.0 && c.bell_q == 0.8 && c.bell_db_per_pct == -0.015 && c.smoothing_ms == 20.0);
    CHECK(!m::seed_tone_curve(fin::Variant::Track).present);
    const m::ToneSettings s = m::tone_settings(c, -100.0f);
    CHECK(std::fabs(s.shelf_db + 6.0) < 1e-12 && std::fabs(s.bell_db - 1.5) < 1e-12);
    const m::ToneSettings z = m::tone_settings(c, 0.0f);
    CHECK(z.shelf_db == 0.0 && z.bell_db == 0.0);
    return 0;
}

bool parses(const char* text, std::string& error) {
    sonora::json::Value v;
    sonora::json::Error e;
    if (!sonora::json::parse(text, v, e)) return false;
    m::ToneCurve c;
    return m::parse_tone_curve(v, c, error);
}

int test_parser_rules() {
    const std::string head = R"({"shelf_hz": 4500, "shelf_q": 0.707, "shelf_db_per_pct": 0.06, "bell_hz": 80,
        "bell_q": 0.8, "bell_db_per_pct": -0.015, "smoothing_ms": 20, "cpu": )";
    std::string err;
    CHECK(parses((head + R"({"mode": "gated", "p999_us": 0, "max_us": 0, "delta_us": 0}})").c_str(), err));
    CHECK(parses((head + R"({"mode": "on", "p999_us": 300, "max_us": 700, "delta_us": 3}})").c_str(), err));
    // (9) `on` needs the measured class D figures.
    CHECK(!parses((head + R"({"mode": "on", "p999_us": 0, "max_us": 0, "delta_us": 0}})").c_str(), err));
    CHECK(err.find("class D") != std::string::npos);
    CHECK(!parses((head + R"({"mode": "on", "p999_us": 401, "max_us": 700, "delta_us": 3}})").c_str(), err));
    CHECK(!parses((head + R"({"mode": "on", "p999_us": 300, "max_us": 801, "delta_us": 3}})").c_str(), err));
    CHECK(!parses((head + R"({"mode": "maybe", "p999_us": 0, "max_us": 0, "delta_us": 0}})").c_str(), err));
    const std::string gated = R"({"mode": "gated", "p999_us": 0, "max_us": 0, "delta_us": 0}})";
    std::string bad = head + gated;
    bad.replace(bad.find("0.06"), 4, "0.08");  // 8 dB at 100 %: past the plan's 6
    CHECK(!parses(bad.c_str(), err) && err.find("shelf_db_per_pct") != std::string::npos);
    bad = head + gated;
    bad.replace(bad.find("4500"), 4, "20000");
    CHECK(!parses(bad.c_str(), err) && err.find("shelf_hz") != std::string::npos);
    bad = head + gated;
    bad.insert(1, R"("extra": 1, )");
    CHECK(!parses(bad.c_str(), err));
    return 0;
}

// (1) and (d): the shape, at three rates.
int test_response() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        const double lo100 = response_db(100.0, -100.0f, rate), k1 = response_db(1000.0, -100.0f, rate);
        const double hi10 = response_db(10000.0, -100.0f, rate), hi16 = response_db(16000.0, -100.0f, rate);
        const double plo100 = response_db(100.0, 100.0f, rate), pk1 = response_db(1000.0, 100.0f, rate);
        const double phi10 = response_db(10000.0, 100.0f, rate);
        std::printf("  %.1f kHz, tilt -100: 100 Hz %+.2f, 1 kHz %+.2f, 10 kHz %+.2f, 16 kHz %+.2f dB; "
                    "tilt +100: 100 Hz %+.2f, 1 kHz %+.2f, 10 kHz %+.2f dB\n",
                    rate / 1000.0, lo100, k1, hi10, hi16, plo100, pk1, phi10);
        CHECK(lo100 >= 0.6 && lo100 <= 1.6 && std::fabs(k1) <= 0.3 && hi10 <= -5.5 && hi10 >= -6.5);
        CHECK(plo100 <= -1.0 && plo100 >= -2.0 && std::fabs(pk1) <= 0.3 && phi10 >= 5.5 && phi10 <= 6.5);
        // (d) a bounded spill under 60 Hz, not counted in low_boost_max_db.
        for (double hz : {30.0, 40.0, 50.0}) {
            const double spill = response_db(hz, -100.0f, rate);
            std::printf("    spill at %.0f Hz, tilt -100: %+.2f dB\n", hz, spill);
            CHECK(spill <= 1.0 && spill >= 0.0);
        }
    }
    return 0;
}

// (2) monotone, 21 points from -100 to +100.
int test_monotone() {
    double last10 = -1e9, last100 = 1e9;
    for (int t = -100; t <= 100; t += 10) {
        const double r10 = response_db(10000.0, static_cast<float>(t), kRate);
        const double r100 = response_db(100.0, static_cast<float>(t), kRate);
        CHECK(r10 > last10 && r100 < last100);
        last10 = r10;
        last100 = r100;
    }
    return 0;
}

bool same_bits(const Planar& a, const Planar& b) {
    for (std::size_t c = 0; c < a.size(); ++c)
        if (std::memcmp(a[c].data(), b[c].data(), a[c].size() * sizeof(float)) != 0) return false;
    return true;
}

// (3) 0 does not write; back at 0 after a use, the output is the input again
// once the glide is over; gated is the identity at any tilt.
int test_identity() {
    m::ToneStage s;
    CHECK(s.prepare(curve_on(), kRate, 2) && s.active() && s.asleep());
    Planar x = sine(3000.0, 0.5, 48000);
    x[1][7] = std::numeric_limits<float>::quiet_NaN();  // untouched means untouched: no write, no NaN fix
    CHECK(same_bits(run(s, x, {0.0f}), x));
    std::vector<float> tilts(188, 0.0f);
    for (std::size_t b = 20; b < 60; ++b) tilts[b] = -70.0f;
    const Planar y = run(s, x, tilts);
    const std::size_t from = 65 * kBlock;  // 60 blocks + the 20 ms glide (960 samples) and a margin
    CHECK(s.asleep());
    for (std::size_t c = 0; c < 2; ++c)
        CHECK(std::memcmp(y[c].data() + from, x[c].data() + from, (x[c].size() - from) * sizeof(float)) == 0);
    CHECK(!same_bits(y, x));
    m::ToneStage g;
    m::ToneCurve gated = curve_on();
    gated.gated = true;
    CHECK(g.prepare(gated, kRate, 2) && !g.active());
    CHECK(same_bits(run(g, x, {-100.0f, 100.0f, 40.0f}), x));
    return 0;
}

double max_step(const Planar& y, const Planar& x, std::size_t lo, std::size_t hi) {
    double mx = 0.0;
    for (std::size_t i = std::max<std::size_t>(lo, 1); i < hi; ++i)
        mx = std::max(mx, static_cast<double>(std::fabs((y[0][i] - x[0][i]) - (y[0][i - 1] - x[0][i - 1]))));
    return mx;
}

// (8) on, off and tilt to tilt; a two-tone signal reaches both sections.
int test_no_click() {
    const auto n = static_cast<std::size_t>(kRate);
    Planar x = sine(90.0, 0.4, n);
    const Planar hf = sine(7000.0, 0.3, n);
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < n; ++i) x[c][i] += hf[c][i];
    const std::size_t at = 30 * kBlock;
    const std::pair<float, float> steps[] = {{0.0f, 100.0f}, {100.0f, 0.0f}, {0.0f, -100.0f}, {-100.0f, 100.0f},
                                             {100.0f, -100.0f}, {50.0f, -50.0f}, {-100.0f, -20.0f}};
    for (const auto& step : steps) {
        std::vector<float> tilts(200, step.second);
        for (std::size_t b = 0; b < 30; ++b) tilts[b] = step.first;
        m::ToneStage s, ra, rb;
        CHECK(s.prepare(curve_on(), kRate, 2) && ra.prepare(curve_on(), kRate, 2) && rb.prepare(curve_on(), kRate, 2));
        const Planar y = run(s, x, tilts);
        CHECK(all_finite(y));
        const double around = max_step(y, x, at - 1, at + 8 * kBlock);
        const double steady = std::max(max_step(run(ra, x, {step.first}), x, 20 * kBlock, n),
                                       max_step(run(rb, x, {step.second}), x, 20 * kBlock, n));
        std::printf("  tilt %+.0f -> %+.0f: max step of (out - in) around the change %.6f, steady %.6f\n", step.first,
                    step.second, around, steady);
        CHECK(around <= 2.0 * steady + 1e-4);
    }
    return 0;
}

int test_no_allocation_layouts_nonfinite() {
    for (std::uint32_t ch : {1u, 2u}) {
        m::ToneStage s;
        CHECK(s.prepare(curve_on(), kRate, ch));
        Planar x = sine(500.0, 0.5, 48000, kRate, ch);
        // In blocks 1 and 2, where the stage runs (block 0 asks 0: it does
        // not touch the buffer at all, non-finite samples included).
        for (std::size_t i = 300; i < 400; ++i) x[0][i] = std::numeric_limits<float>::quiet_NaN();
        x[0][520] = std::numeric_limits<float>::infinity();
        std::vector<float> tilts;
        for (int b = 0; b < 188; ++b) tilts.push_back(b % 7 == 0 ? 0.0f : static_cast<float>((b * 37) % 201 - 100));
        tilts[50] = std::numeric_limits<float>::quiet_NaN();
        g_allocations.store(0);
        g_counting.store(true);
        run_in_place(s, x, tilts);
        g_counting.store(false);
        const Planar& y = x;
        std::printf("  %u ch: %ld allocations in %zu process() calls, tilt moving\n", ch, g_allocations.load(),
                    tilts.size());
        CHECK(g_allocations.load() == 0 && all_finite(y));
    }
    return 0;
}

}  // namespace

int main() {
    const int failed = test_seed_curve() + test_parser_rules() + test_response() + test_monotone() +
                       test_identity() + test_no_click() + test_no_allocation_layouts_nonfinite();
    if (failed == 0) std::printf("test_native_finisher_modern_tone_stage: pass\n");
    return failed == 0 ? 0 : 1;
}
