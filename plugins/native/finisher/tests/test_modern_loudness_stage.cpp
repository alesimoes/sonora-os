// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Loudness stage alone (ADR-0356 section 16; plan
// finisher.role_rack 11d), on the real clip kernel through the native
// factory, with the seed's three numbers forced on (the gate is the
// processor's business, test_modern_loudness_render):
//   - `loud` 0 leaves the buffer bit for bit, before and after a use (4);
//   - a gated or absent curve builds nothing and renders the input (7);
//   - process() never allocates, any `loud`, a change included (6, the
//     counting half; RTSan runs the same calls in the sanitizer job);
//   - a step of `loud` under signal: no sample step of (out - in) above the
//     steady clipped output's own, the 20 ms ramps' reference (9);
//   - mono and stereo, finite output on non-finite input (11);
//   - the macro: three numbers linear in `loud`, the clip's ranges at 200 %;
//   - the `loud_curve` parser's rules.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/finisher/modern/loudness.h"
#include "sonora/finisher/modern/path_factory_native.h"
#include "sonora/finisher/modern/seed.h"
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

// The seed's numbers, forced on: this file tests the stage, not the gate.
m::LoudCurve curve_on() {
    m::LoudCurve c = m::seed_loud_curve(fin::Variant::Master);
    c.gated = false;
    return c;
}

bool prepared(m::LoudnessStage& s, std::uint32_t channels, const m::LoudCurve& c = curve_on()) {
    auto factory = m::make_native_path_factory();
    std::string error;
    const bool ok = s.prepare(c, *factory, kRate, kBlock, channels, error);
    if (!ok) std::fprintf(stderr, "loudness prepare: %s\n", error.c_str());
    return ok;
}

Planar sine(double hz, double amp, std::size_t n, std::uint32_t channels = 2) {
    Planar x(channels, std::vector<float>(n));
    for (auto& c : x)
        for (std::size_t i = 0; i < n; ++i) c[i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / kRate));
    return x;
}

// Runs the stage over x in blocks; louds[b] is block b's `loud`.
Planar run(m::LoudnessStage& s, Planar x, const std::vector<float>& louds) {
    const std::size_t n = x[0].size();
    for (std::size_t at = 0, b = 0; at < n; at += kBlock, ++b) {
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - at));
        float* io[2] = {x[0].data() + at, x[x.size() > 1 ? 1 : 0].data() + at};
        s.process(io, frames, louds[std::min(b, louds.size() - 1)]);
    }
    return x;
}

bool all_finite(const Planar& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v)) return false;
    return true;
}

int test_seed_curve() {
    const m::LoudCurve& c = m::seed_loud_curve(fin::Variant::Master);
    CHECK(c.present && c.input_db == 0.0 && c.ceiling_db == -4.7 && c.makeup_db == 2.0);
    CHECK(c.softness == 70.0 && c.smoothing_ms == 20.0);
    CHECK(!m::seed_loud_curve(fin::Variant::Track).present);
    // Linear in `loud` from 0, and inside the clip's ranges at 200 %.
    const m::LoudSettings z = m::loud_settings(c, 0.0f), h = m::loud_settings(c, 100.0f),
                          t = m::loud_settings(c, 200.0f);
    CHECK(z.input_db == 0.0 && z.ceiling_db == 0.0 && z.makeup_db == 0.0);
    CHECK(std::fabs(h.ceiling_db + 4.7) < 1e-12 && std::fabs(h.makeup_db - 2.0) < 1e-12);
    CHECK(std::fabs(t.ceiling_db + 9.4) < 1e-12 && std::fabs(t.makeup_db - 4.0) < 1e-12 && t.ceiling_db >= -12.0);
    CHECK(m::loud_settings(c, std::numeric_limits<float>::quiet_NaN()).makeup_db == 0.0);
    CHECK(m::loud_settings(c, 900.0f).makeup_db == t.makeup_db);
    return 0;
}

bool parses(const char* text, std::string& error) {
    sonora::json::Value v;
    sonora::json::Error e;
    if (!sonora::json::parse(text, v, e)) return false;
    m::LoudCurve c;
    return m::parse_loud_curve(v, c, error);
}

int test_parser_rules() {
    std::string error;
    const char* base = R"({"input_db": 0, "ceiling_db": -4.7, "makeup_db": 2, "softness": 70, "smoothing_ms": 20,)";
    CHECK(parses((std::string(base) + R"("cpu": {"mode": "gated", "p999_us": 0, "max_us": 0, "delta_us": 0}})").c_str(),
                 error));
    CHECK(parses((std::string(base) + R"("cpu": {"mode": "on", "p999_us": 300, "max_us": 700, "delta_us": 5}})").c_str(),
                 error));
    // `on` without a figure inside class D is refused, and the rule is named.
    CHECK(!parses((std::string(base) + R"("cpu": {"mode": "on", "p999_us": 450, "max_us": 700, "delta_us": 5}})").c_str(),
                  error) && error.find("class D") != std::string::npos);
    CHECK(!parses((std::string(base) + R"("cpu": {"mode": "on", "p999_us": 300, "max_us": 900, "delta_us": 5}})").c_str(),
                  error));
    CHECK(!parses(R"({"input_db": 0, "ceiling_db": -7, "makeup_db": 2, "softness": 70, "smoothing_ms": 20,
                      "cpu": {"mode": "gated", "p999_us": 0, "max_us": 0, "delta_us": 0}})", error) &&
          error.find("ceiling_db") != std::string::npos);
    CHECK(!parses(R"({"input_db": 0, "ceiling_db": -4.7, "makeup_db": 2, "softness": 70, "smoothing_ms": 20,
                      "cpu": {"mode": "gated", "p999_us": 0, "max_us": 0, "delta_us": 0}, "extra": 1})", error));
    return 0;
}

// (4) and (7): 0 is the input to the bit; gated or absent builds nothing.
int test_zero_and_gated_are_identity() {
    const Planar x = sine(997.0, 0.9, 24000);
    m::LoudnessStage s;
    CHECK(prepared(s, 2) && s.active());
    CHECK(run(s, x, {0.0f}) == x);
    // After a use, back at 0 and settled (20 ms = 960 samples, 4 blocks), the buffer is untouched again.
    std::vector<float> used(94, 0.0f);
    for (std::size_t b = 0; b < 40; ++b) used[b] = 100.0f;
    const Planar y = run(s, x, used);
    CHECK(y != x);
    const std::size_t from = 50 * kBlock;
    for (std::size_t c = 0; c < 2; ++c)
        CHECK(std::equal(y[c].begin() + static_cast<long>(from), y[c].end(), x[c].begin() + static_cast<long>(from)));
    m::LoudnessStage gated;
    m::LoudCurve g = curve_on();
    g.gated = true;
    CHECK(prepared(gated, 2, g) && !gated.active());
    CHECK(run(gated, x, {150.0f}) == x);
    m::LoudnessStage absent;
    CHECK(prepared(absent, 2, m::LoudCurve{}) && !absent.active());
    CHECK(run(absent, x, {150.0f}) == x);
    return 0;
}

// (6) the counting half: no allocation in process(), any `loud`, changes included.
int test_no_allocation() {
    m::LoudnessStage s;
    CHECK(prepared(s, 2));
    Planar x = sine(220.0, 0.8, kBlock);
    float* io[2] = {x[0].data(), x[1].data()};
    g_allocations.store(0);
    g_counting.store(true);
    for (int b = 0; b < 400; ++b) s.process(io, kBlock, static_cast<float>((b / 20) % 3) * 100.0f);
    s.reset();
    s.process(io, kBlock, 200.0f);
    g_counting.store(false);
    std::printf("  loudness stage: %ld allocations in 401 process() calls\n", g_allocations.load());
    CHECK(g_allocations.load() == 0);
    return 0;
}

// (9) A step of `loud` under signal ramps over 20 ms: the largest sample step
// of (out - in) around the change stays within twice the steady clipped
// output's own (a jump of the ceiling or the make-up would be many times it).
double max_step(const Planar& y, const Planar& x, std::size_t lo, std::size_t hi) {
    double m = 0.0;
    for (std::size_t i = std::max<std::size_t>(lo, 1); i < hi; ++i)
        m = std::max(m, static_cast<double>(std::fabs((y[0][i] - x[0][i]) - (y[0][i - 1] - x[0][i - 1]))));
    return m;
}

int test_no_click() {
    const Planar x = sine(220.0, 0.8, static_cast<std::size_t>(1.0 * kRate));
    const std::size_t at = 30 * kBlock;
    for (const auto& step : {std::pair<float, float>{0.0f, 100.0f}, {100.0f, 0.0f}, {0.0f, 200.0f}, {50.0f, 200.0f}}) {
        std::vector<float> louds(200, step.second);
        for (std::size_t b = 0; b < 30; ++b) louds[b] = step.first;
        m::LoudnessStage s, ref;
        CHECK(prepared(s, 2) && prepared(ref, 2));
        const Planar y = run(s, x, louds);
        const Planar z = run(ref, x, {std::max(step.first, step.second)});
        CHECK(all_finite(y));
        const double around = max_step(y, x, at - 1, at + 8 * kBlock);
        const double steady = max_step(z, x, 20 * kBlock, x[0].size());
        std::printf("  loud %.0f -> %.0f: max step of (out - in) around the change %.6f, steady at %.0f %% %.6f\n",
                    step.first, step.second, around, std::max(step.first, step.second), steady);
        CHECK(around <= 2.0 * steady + 1e-4);
    }
    return 0;
}

// (11) mono and stereo; no latency; finite on non-finite input; loud raises level.
int test_layouts_and_nonfinite() {
    for (std::uint32_t ch : {1u, 2u}) {
        m::LoudnessStage s;
        CHECK(prepared(s, ch));
        const Planar x = sine(440.0, 0.3, 9600, ch);
        const Planar y = run(s, x, {100.0f});
        CHECK(all_finite(y));
        // 0.3 is under the knee at -4.7 dB: the make-up alone, +2 dB, once the 20 ms fade is in.
        const double ratio = static_cast<double>(y[0][5000]) / x[0][5000];
        std::printf("  %u ch: gain under the knee at 100 %%: %.4f (want %.4f)\n", ch, ratio, std::pow(10.0, 0.1));
        CHECK(std::fabs(ratio - std::pow(10.0, 0.1)) < 1e-3);
        // Zero latency: a sample's gain is its own, no shift.
        CHECK(std::fabs(y[0][5001] / x[0][5001] - ratio) < 1e-3);
        Planar bad = x;
        for (std::size_t i = 100; i < 200; ++i) bad[0][i] = std::numeric_limits<float>::quiet_NaN();
        bad[0][300] = std::numeric_limits<float>::infinity();
        CHECK(all_finite(run(s, bad, {100.0f})));
    }
    return 0;
}

}  // namespace

int main() {
    const int failed = test_seed_curve() + test_parser_rules() + test_zero_and_gated_are_identity() +
                       test_no_allocation() + test_no_click() + test_layouts_and_nonfinite();
    if (failed == 0) std::printf("test_native_finisher_modern_loudness_stage: pass\n");
    return failed == 0 ? 0 : 1;
}
