// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum on the audio thread: no heap allocation in process(),
// with a model and without, every Shape stage on and moving, and while a
// control thread swaps models under it; the output stays finite through
// the swaps; the parameter table is the contract's (ADR-0325 §3). The
// allocation counter is per thread, so the loader's own allocations (it
// builds networks) are not counted.
//
//   test_native_tonematch_drum_rt
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "sonora/native/tonematch_drum.h"
#include "test_data.h"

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

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora;
using native::TonematchDrum;
using P = sonora::tonematch_drum::Param;
namespace td = tmd_test;
namespace tmd = native::tonematch_drum;

constexpr std::uint32_t kBlock = 128;

// One block of a decaying 60 Hz "kick" every 0.25 s, stereo in, through
// process() with `events`, counting heap calls on this thread only.
// Returns false on a non-finite sample.
bool block(TonematchDrum& p, std::uint32_t& phase, const native::ParamEvent* events = nullptr,
           std::uint32_t n_events = 0) {
    static thread_local std::vector<float> l(kBlock), r(kBlock);
    for (std::uint32_t i = 0; i < kBlock; ++i, ++phase) {
        const double t = static_cast<double>(phase % 12000u) / 48000.0;
        l[i] = static_cast<float>(0.7 * std::sin(2.0 * 3.141592653589793 * 60.0 * t) * std::exp(-t / 0.08));
        r[i] = l[i];
    }
    const float* in[2] = {l.data(), r.data()};
    float* out[2] = {l.data(), r.data()};
    t_counting = true;
    p.process(native::AudioBuffers{in, out, nullptr, 2, 0, kBlock}, events, n_events, native::Transport{});
    t_counting = false;
    for (std::uint32_t i = 0; i < kBlock; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) return false;
    return true;
}

int test_contract_params() {
    auto p = native::make_tonematch_drum();
    const native::Descriptor& d = p->descriptor();
    CHECK(d.param_count == tmd::kParamCount);
    for (std::size_t k = 0; k < sonora::tonematch_drum::kParamCount; ++k) {
        const sonora::tonematch_drum::ParamSpec& s = sonora::tonematch_drum::param_specs()[k];
        const native::ParamInfo& i = d.params[k + 1];
        CHECK(std::string(s.id) == i.id);
        CHECK(s.min == i.min && s.max == i.max && s.def == i.def);
        CHECK(s.stepped == (i.taper == native::Taper::Stepped));
    }
    // Voice is reserved (ADR-0327 §3): not automatable, so no host can
    // drive a stage that does nothing.
    CHECK(!d.params[tmd::index_of(P::VoiceBlend)].automatable);
    return 0;
}

// Every stage on, automation moving them in-block, with and without a model.
int test_no_alloc_steady() {
    for (int with_model = 0; with_model < 2; ++with_model) {
        auto p = native::make_tonematch_drum();
        p->set_budget(tmd::Budget{1e12, 1e12});
        std::string msg;
        if (with_model != 0)
            CHECK(p->load_models(td::nam("feather.nam"), nullptr, msg) == TonematchDrum::LoadResult::Ok);
        p->set_param(tmd::index_of(P::GateThresholdDb), -60.0f);
        p->set_param(tmd::index_of(P::TransientAttackDb), 6.0f);
        p->set_param(tmd::index_of(P::CompThresholdDb), -20.0f);
        p->set_param(tmd::index_of(P::CompRatio), 4.0f);
        p->set_param(tmd::index_of(P::Eq1GainDb), 4.0f);
        p->set_param(tmd::index_of(P::SatDriveDb), 12.0f);
        p->set_param(tmd::index_of(P::TrimHighDb), 3.0f);
        CHECK(p->prepare(48000.0, kBlock, 2));
        g_allocations = 0;
        std::uint32_t phase = 0;
        for (int b = 0; b < 400; ++b) {
            // Moves that cross the "off" ends, so the natives' bypass
            // crossfades run too.
            const native::ParamEvent ev[] = {
                {17, tmd::index_of(P::Eq2FreqHz), b % 2 == 0 ? 300.0f : 900.0f},
                {40, tmd::index_of(P::CompRatio), b % 50 < 25 ? 1.0f : 6.0f},
                {64, tmd::index_of(P::SatDriveDb), b % 60 < 30 ? 0.0f : 20.0f},
                {90, tmd::index_of(P::ShapeAmount), b % 2 == 0 ? 0.4f : 1.0f},
                {100, tmd::index_of(P::GateThresholdDb), b % 80 < 40 ? -96.0f : -40.0f},
            };
            CHECK(block(*p, phase, ev, 5));
        }
        CHECK(g_allocations.load() == 0);
    }
    return 0;
}

// The control thread swaps between the feather model, the eco LSTM and no
// model while this thread renders: nothing allocated here, every sample
// finite, every load answered.
int test_swap_under_audio() {
    auto p = native::make_tonematch_drum();
    p->set_budget(tmd::Budget{1e12, 1e12});
    const ampcab::NamModel feather = td::nam("feather.nam");
    const ampcab::NamModel eco = td::nam("lstm_1x16.nam");
    std::string msg;
    CHECK(p->load_models(feather, &eco, msg) == TonematchDrum::LoadResult::Ok);
    p->set_param(tmd::index_of(P::CompRatio), 3.0f);
    CHECK(p->prepare(48000.0, kBlock, 2));
    std::atomic<bool> stop{false};
    std::atomic<int> oks{0};
    std::thread loader([&] {
        std::string m;
        for (int k = 0; !stop.load(); ++k) {
            TonematchDrum::LoadResult r;
            if (k % 3 == 2) r = p->clear_model();
            else r = p->load_models(k % 3 == 0 ? eco : feather, nullptr, m);
            if (r == TonematchDrum::LoadResult::Ok) oks.fetch_add(1);
            std::this_thread::yield();
        }
    });
    g_allocations = 0;
    std::uint32_t phase = 0;
    bool finite = true;
    // Progress-bounded, not timed: render until the loader has swapped a
    // number of times, with a block cap so a stuck loader fails, not hangs.
    for (int b = 0; b < 200000 && oks.load() < 12; ++b) finite = block(*p, phase) && finite;
    stop = true;
    loader.join();
    CHECK(oks.load() >= 12);
    CHECK(finite);
    CHECK(g_allocations.load() == 0);
    return 0;
}

}  // namespace

int main() {
    int fails = 0;
    fails += test_contract_params();
    fails += test_no_alloc_steady();
    fails += test_swap_under_audio();
    if (fails == 0) std::printf("native_tonematch_drum_rt: ok\n");
    return fails == 0 ? 0 : 1;
}
