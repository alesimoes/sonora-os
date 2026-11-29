// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Tube Drive (neural) on the audio thread: no heap call in process();
// the latency it reports is the delay of its dry path and of its bypass, at
// every rate (PDC is sample-accurate or it is wrong); non-finite input never
// reaches the output and does not stay in the network; a parameter step is a
// ramp, not a click; and what a 128-sample block costs here, against class E.
//
//   test_native_tubeneural_rt
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <new>

#include "support.h"

namespace {
thread_local bool t_counting = false;
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (t_counting) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept {
    if (t_counting && p != nullptr) g_allocations.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {

using namespace sonora;
using namespace tubeneural_test;
namespace tn = native::tubeneural;

// One stereo block in place, with optional events.
void block(native::Processor& p, std::vector<float>& l, std::vector<float>& r, const native::ParamEvent* events,
           std::uint32_t count) {
    const float* in[2] = {l.data(), r.data()};
    float* out[2] = {l.data(), r.data()};
    p.process(native::AudioBuffers{in, out, nullptr, 2, 0, kBlock}, events, count, native::Transport{});
}

int test_no_heap_in_process() {
    for (const double rate : {44100.0, 48000.0}) {  // with and without the resampler pair
        auto p = make_loaded(rate, 2);
        CHECK(p != nullptr);
        std::vector<float> l(kBlock), r(kBlock);
        g_allocations.store(0);
        for (int k = 0; k < 200; ++k) {
            for (std::uint32_t i = 0; i < kBlock; ++i)
                l[i] = r[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * (k * kBlock + i) / rate));
            // A parameter moving and the bypass toggling are process() paths too.
            const native::ParamEvent ev[2] = {{0, tn::kInput, static_cast<float>(k % 12)},
                                              {64, tn::kBypass, k % 50 == 49 ? 1.0f : 0.0f}};
            t_counting = true;
            block(*p, l, r, ev, 2);
            t_counting = false;
        }
        CHECK(g_allocations.load() == 0);
    }
    return 0;
}

// The first sample of an impulse through `p`, or -1.
int impulse_delay(native::Processor& p, std::size_t frames) {
    std::vector<float> in(frames, 0.0f);
    in[0] = 0.5f;
    const std::vector<float> out = run(p, in, 2);
    for (std::size_t i = 0; i < out.size(); ++i)
        if (std::fabs(out[i]) > 0.25f) return static_cast<int>(i);
    return -1;
}

int test_reported_latency_is_the_measured_delay() {
    for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0}) {
        // Dry path: mix 0 is the input, late by exactly latency().
        auto dry = make_loaded(rate, 2);
        CHECK(dry != nullptr);
        dry->set_param(tn::kMix, 0.0f);
        const int latency = static_cast<int>(dry->latency());
        const int dry_delay = impulse_delay(*dry, 4096);
        // Bypass: compensated by the same figure.
        auto by = make_loaded(rate, 2);
        CHECK(by != nullptr);
        by->set_param(tn::kBypass, 1.0f);
        const int bypass_delay = impulse_delay(*by, 4096);
        std::printf("tubeneural: %.0f Hz: reported latency %d, dry path %d, bypass %d samples\n", rate, latency,
                    dry_delay, bypass_delay);
        CHECK(dry_delay == latency);
        CHECK(bypass_delay == latency);
        if (rate == 48000.0) CHECK(latency == 0);
    }
    return 0;
}

int test_non_finite_input_stays_out() {
    auto p = make_loaded(48000.0, 2);
    CHECK(p != nullptr);
    std::vector<float> l(kBlock), r(kBlock);
    const float bad[3] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e30f};
    std::uint32_t phase = 0;
    for (int k = 0; k < 60; ++k) {
        for (std::uint32_t i = 0; i < kBlock; ++i, ++phase)
            l[i] = r[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * phase / 48000.0));
        if (k >= 10 && k < 13) l[17] = r[90] = bad[k - 10];
        block(*p, l, r, nullptr, 0);
        for (std::uint32_t i = 0; i < kBlock; ++i) CHECK(std::isfinite(l[i]) && std::isfinite(r[i]));
    }
    // The network recovered: clean input gives audio again, not a held zero.
    double energy = 0.0;
    for (std::uint32_t i = 0; i < kBlock; ++i) energy += static_cast<double>(l[i]) * l[i];
    CHECK(energy > 1e-4);
    return 0;
}

// A step of Output and of Mix on a steady signal: the largest sample-to-
// sample change stays that of a ramp. Mix 0 makes the output the input
// times the output gain, so the gain's own path is what is measured.
int test_parameter_steps_are_ramps() {
    auto p = make_loaded(48000.0, 2);
    CHECK(p != nullptr);
    p->set_param(tn::kMix, 0.0f);
    std::vector<float> l(kBlock), r(kBlock);
    double worst = 0.0;
    float last = 0.5f;
    for (int k = 0; k < 80; ++k) {
        std::fill(l.begin(), l.end(), 0.5f);
        std::fill(r.begin(), r.end(), 0.5f);
        const native::ParamEvent ev = {40, tn::kOutput, -24.0f};
        block(*p, l, r, &ev, k == 10 ? 1 : 0);
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            worst = std::max(worst, std::fabs(static_cast<double>(l[i]) - last));
            last = l[i];
        }
    }
    std::printf("tubeneural: output 0 -> -24 dB on 0.5 DC: largest step %.5f, settles at %.5f\n", worst, last);
    CHECK(std::fabs(last - 0.5 * std::pow(10.0, -24.0 / 20.0)) < 1e-3);  // it arrived
    CHECK(worst < 0.002);  // 0.47 of travel over 50 ms, never in one sample
    return 0;
}

// Printed for the record, never asserted: no test here depends on the wall
// clock. The class-E gate is the load-time timing (amp.h), which refuses the
// capture on a machine that cannot run it; ADR-0322 holds the kernel's figures.
int print_block_cost() {
    auto p = make_loaded(48000.0, 2);
    CHECK(p != nullptr);
    std::vector<float> l(kBlock), r(kBlock);
    std::vector<double> us;
    us.reserve(2000);
    std::uint32_t phase = 0;
    for (int k = 0; k < 2000; ++k) {
        for (std::uint32_t i = 0; i < kBlock; ++i, ++phase)
            l[i] = r[i] = 0.3f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * phase / 48000.0));
        const auto t0 = std::chrono::steady_clock::now();
        block(*p, l, r, nullptr, 0);
        us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
    }
    std::sort(us.begin(), us.end());
    const double p50 = us[us.size() / 2], p999 = us[us.size() * 999 / 1000];
    std::printf("tubeneural: 128-frame stereo block at 48 kHz: p50 %.0f us, p99.9 %.0f us, max %.0f us "
                "(class E: 250 us p99.9, 500 us max)\n",
                p50, p999, us.back());
    return 0;
}

}  // namespace

int main() {
    if (test_no_heap_in_process() != 0) return 1;
    if (test_reported_latency_is_the_measured_delay() != 0) return 1;
    if (test_non_finite_input_stays_out() != 0) return 1;
    if (test_parameter_steps_are_ramps() != 0) return 1;
    if (print_block_cost() != 0) return 1;
    std::puts("native_tubeneural_rt: ok");
    return 0;
}
