// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS Stereo Lock's editor (ui/qt/src/stereo_lock_layout.h) assumes of the
// processor, against the real descriptor: every parameter key it binds, the
// four curves it draws, a reading on signal and the no-reading
// sentinel (ADR-0383 Amendment 1) on silence, nothing rejected by the
// telemetry block, and no heap call in process(). Its own file and target so
// test_editors.cpp stays under the 500-line guideline.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "sonora/native/processor_base.h"
#include "sonora/native/stereo_lock.h"

namespace {
int failures = 0;
std::atomic<long> g_allocations{0};
}  // namespace

#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

void* operator new(std::size_t size) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size > 0 ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace sonora;
using namespace sonora::native;

namespace {

constexpr std::uint32_t kBlock = 256;
constexpr double kRate = 48000.0;

// The editor's keys (stereo_lock_layout.cpp stereo_lock_keys()), written out
// here because the native tests do not link the Qt module.
std::vector<std::string> editor_keys() {
    std::vector<std::string> k = {"mix", "output", "threshold", "window", "attack", "release",
                                  "law", "strength", "monitor"};
    for (int i = 1; i <= 5; ++i) k.push_back("x" + std::to_string(i));
    for (int b = 1; b <= 6; ++b)
        for (const char* what : {"balance", "max", "target", "amount", "bal_depth", "depth", "range", "attack", "release",
                                 "solo", "comp", "comp_thr", "comp_ratio", "comp_att", "comp_rel", "comp_gain"})
            k.push_back("b" + std::to_string(b) + "_" + what);
    return k;
}

void keys_and_curves(Processor& p) {
    const Descriptor& d = p.descriptor();
    std::set<std::string> ids;
    for (std::uint32_t i = 0; i < d.param_count; ++i) ids.insert(d.params[i].id);
    for (const std::string& k : editor_keys()) {
        if (ids.count(k) == 0) std::fprintf(stderr, "stereo_lock: editor key %s not in the descriptor\n", k.c_str());
        CHECK(ids.count(k) == 1);
    }
    const UiHints* ui = p.ui_hints();
    CHECK(ui != nullptr);
    if (ui == nullptr) return;
    // stereo_lock_layout.h: curve ids 0..3 in this order, six points a series.
    const char* const want[] = {"balance", "correlation", "width", "reduction"};
    const std::uint32_t series[] = {3, 2, 3, 2};
    CHECK(ui->curve_count == 4);
    for (std::uint32_t c = 0; c < 4 && c < ui->curve_count; ++c) {
        CHECK(std::strcmp(ui->curves[c].id, want[c]) == 0);
        CHECK(ui->curves[c].points == series[c] * stereo_lock::kBands);
    }
}

// `blocks` of noise, the right `skew_db` louder (correlated), or silence.
void run(Processor& p, int blocks, double amp, double skew_db, std::uint32_t& seed) {
    float l[kBlock], r[kBlock], ol[kBlock], orr[kBlock];  // on the stack: the allocation count stays clean
    const float* in[2] = {l, r};
    float* out[2] = {ol, orr};
    const double g = std::pow(10.0, skew_db / 20.0);
    for (int b = 0; b < blocks; ++b) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
            const double x = amp * (static_cast<double>(seed) / 4294967295.0 * 2.0 - 1.0);
            l[i] = static_cast<float>(x);
            r[i] = static_cast<float>(g * x);
        }
        AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        p.process(io, nullptr, 0, Transport{});
    }
}

void readings() {
    auto p = make_stereo_lock();
    auto* base = dynamic_cast<ProcessorBase*>(p.get());
    CHECK(base != nullptr && p->prepare(kRate, kBlock, 2));
    if (base == nullptr) return;
    keys_and_curves(*p);
    plugin::TelemetrySnapshot s;
    std::uint32_t seed = 12345;

    // Nothing played yet: every point is no reading.
    run(*p, 2, 0.0, 0.0, seed);
    CHECK(base->telemetry().read(s));
    for (std::uint32_t c = 0; c < stereo_lock::kCurveCount; ++c)
        for (std::uint32_t i = 0; i < s.curve_points[c]; ++i) CHECK(s.curves[c][i] == stereo_lock::kNoReading);

    // Two seconds of broadband noise, right 4 dB up: every band reads it.
    const long before = g_allocations.load();
    run(*p, 375, 0.3, 4.0, seed);
    CHECK(g_allocations.load() == before);
    CHECK(base->telemetry().read(s));
    using namespace stereo_lock;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const float in = s.curves[kCurveBalance][curve_point(kSeriesIn, b)];
        CHECK(in > 3.0f && in < 5.0f);
        CHECK(s.curves[kCurveCorrelation][curve_point(kSeriesIn, b)] > 0.95f);
        CHECK(std::fabs(s.curves[kCurveBalance][curve_point(kSeriesOut, b)]) < 6.0f);
        CHECK(s.curves[kCurveWidth][curve_point(kSeriesIn, b)] < -6.0f);  // correlated: narrow
        CHECK(s.curves[kCurveReduction][curve_point(kSeriesMid, b)] == 0.0f);
    }

    // Ten seconds of silence: back to no reading, and nothing rejected.
    run(*p, 1875, 0.0, 0.0, seed);
    CHECK(base->telemetry().read(s));
    for (std::uint32_t c = 0; c < stereo_lock::kCurveCount; ++c)
        for (std::uint32_t i = 0; i < s.curve_points[c]; ++i) CHECK(s.curves[c][i] == stereo_lock::kNoReading);
    CHECK(base->telemetry().block().rejected.load() == 0);
}

}  // namespace

int main() {
    readings();
    if (failures != 0) return EXIT_FAILURE;
    std::printf("native editors, stereo lock: ok\n");
    return EXIT_SUCCESS;
}
