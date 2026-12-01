// SPDX-License-Identifier: GPL-3.0-or-later
//
// The meter's stereo readings (stereo_image.h, through TrackMeter):
// correlation, L/R balance and mid/side balance on synthetic signals, the
// "none yet" values on silence and after a reset, non-finite input, and no
// allocation in process().
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <vector>

#include "check.h"
#include "sonora/dsp/meter.h"

namespace {
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t size) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size > 0 ? size : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using sonora::dsp::TrackMeter;

constexpr double kRate = 48000.0;
constexpr std::uint32_t kBlock = 128;
constexpr double kPi = 3.14159265358979323846;

// Feeds `seconds` of L = gl * sin, R = gr * sin (a second, unrelated tone
// added to R when `other` is set) in kBlock pieces.
void feed(TrackMeter& m, double seconds, float gl, float gr, bool other = false) {
    std::vector<float> l(kBlock), r(kBlock);
    const float* in[2] = {l.data(), r.data()};
    const std::uint32_t blocks = static_cast<std::uint32_t>(seconds * kRate / kBlock);
    std::uint64_t n = 0;
    for (std::uint32_t b = 0; b < blocks; ++b) {
        for (std::uint32_t i = 0; i < kBlock; ++i, ++n) {
            const double t = static_cast<double>(n) / kRate;
            const float s = static_cast<float>(std::sin(2.0 * kPi * 997.0 * t));
            l[i] = gl * s;
            r[i] = gr * s;
            if (other) r[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPi * 3001.0 * t));
        }
        m.process(in, kBlock);
    }
}

bool prepared(TrackMeter& m) { return m.prepare(kRate, kBlock, 2); }

int silence_reads_none_yet() {
    TrackMeter m;
    CHECK(prepared(m));
    CHECK(m.correlation() == 2.0f);
    CHECK(m.balance_lr_db() == 0.0f);
    CHECK(m.balance_ms_db() == -200.0f);
    feed(m, 0.5, 0.0f, 0.0f);
    CHECK(m.correlation() == 2.0f);
    CHECK(m.balance_lr_db() == 0.0f);
    CHECK(m.balance_ms_db() == -200.0f);
    return 0;
}

int identical_channels_read_mono() {
    TrackMeter m;
    CHECK(prepared(m));
    feed(m, 3.0, 0.5f, 0.5f);
    CHECK(m.correlation() > 0.99f && m.correlation() <= 1.0f);
    CHECK(std::fabs(m.balance_lr_db()) < 0.1f);
    CHECK(m.balance_ms_db() < -60.0f);
    return 0;
}

int opposite_channels_read_minus_one() {
    TrackMeter m;
    CHECK(prepared(m));
    feed(m, 3.0, 0.5f, -0.5f);
    CHECK(m.correlation() < -0.99f && m.correlation() >= -1.0f);
    CHECK(std::fabs(m.balance_lr_db()) < 0.1f);
    CHECK(m.balance_ms_db() > 60.0f);
    return 0;
}

int left_only_clamps_the_balance() {
    TrackMeter m;
    CHECK(prepared(m));
    feed(m, 2.0, 0.5f, 0.0f);
    CHECK(m.balance_lr_db() == -40.0f);
    CHECK(m.correlation() == 0.0f);
    // M = S = L/2: equal levels.
    CHECK(std::fabs(m.balance_ms_db()) < 0.1f);
    TrackMeter r;
    CHECK(prepared(r));
    feed(r, 2.0, 0.0f, 0.5f);
    CHECK(r.balance_lr_db() == 40.0f);
    return 0;
}

int right_6db_louder_reads_plus_6() {
    TrackMeter m;
    CHECK(prepared(m));
    feed(m, 2.0, 0.25f, 0.5f);
    CHECK(std::fabs(m.balance_lr_db() - 6.02f) < 0.1f);
    CHECK(m.correlation() > 0.99f);
    return 0;
}

int unrelated_tones_read_near_zero() {
    TrackMeter m;
    CHECK(prepared(m));
    feed(m, 4.0, 0.5f, 0.0f, true);
    CHECK(std::fabs(m.correlation()) < 0.1f);
    return 0;
}

int returns_to_none_after_silence_and_reset() {
    TrackMeter m;
    CHECK(prepared(m));
    feed(m, 1.0, 0.5f, 0.5f);
    CHECK(m.correlation() > 0.9f);
    // The 1 s and 400 ms smoothers fall below the silence floor.
    feed(m, 30.0, 0.0f, 0.0f);
    CHECK(m.correlation() == 2.0f);
    CHECK(m.balance_lr_db() == 0.0f);
    CHECK(m.balance_ms_db() == -200.0f);

    feed(m, 1.0, 0.5f, -0.5f);
    CHECK(m.correlation() < -0.9f);
    m.request_reset();
    float z[kBlock] = {};
    const float* in[2] = {z, z};
    m.process(in, kBlock);
    CHECK(m.correlation() == 2.0f);
    CHECK(m.balance_ms_db() == -200.0f);
    return 0;
}

int nonfinite_is_silence_and_readings_stay_finite() {
    TrackMeter m;
    CHECK(prepared(m));
    float l[kBlock], r[kBlock];
    for (std::uint32_t i = 0; i < kBlock; ++i) {
        l[i] = std::numeric_limits<float>::quiet_NaN();
        r[i] = std::numeric_limits<float>::infinity();
    }
    const float* in[2] = {l, r};
    for (int b = 0; b < 100; ++b) m.process(in, kBlock);
    CHECK(m.correlation() == 2.0f);
    CHECK(m.balance_ms_db() == -200.0f);
    feed(m, 2.0, 0.5f, 0.5f);
    CHECK(std::isfinite(m.correlation()) && m.correlation() > 0.99f);
    CHECK(std::isfinite(m.balance_lr_db()) && std::isfinite(m.balance_ms_db()));
    return 0;
}

int mono_meter_reads_none_yet() {
    TrackMeter m;
    CHECK(m.prepare(kRate, kBlock, 1));
    float x[kBlock];
    for (std::uint32_t i = 0; i < kBlock; ++i) x[i] = 0.5f;
    const float* in[1] = {x};
    m.process(in, kBlock);
    CHECK(m.correlation() == 2.0f);
    CHECK(m.balance_ms_db() == -200.0f);
    return 0;
}

int process_does_not_allocate() {
    TrackMeter m;
    CHECK(prepared(m));
    std::vector<float> l(kBlock, 0.25f), r(kBlock, -0.125f);
    const float* in[2] = {l.data(), r.data()};
    const long before = g_allocations.load();
    for (int b = 0; b < 1000; ++b) m.process(in, kBlock);
    const float c = m.correlation() + m.balance_lr_db() + m.balance_ms_db();
    CHECK(g_allocations.load() == before);
    CHECK(std::isfinite(c));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += silence_reads_none_yet();
    failed += identical_channels_read_mono();
    failed += opposite_channels_read_minus_one();
    failed += left_only_clamps_the_balance();
    failed += right_6db_louder_reads_plus_6();
    failed += unrelated_tones_read_near_zero();
    failed += returns_to_none_after_silence_and_reset();
    failed += nonfinite_is_silence_and_readings_stay_finite();
    failed += mono_meter_reads_none_yet();
    failed += process_does_not_allocate();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("meter stereo: ok\n");
    return 0;
}
