// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match on the audio thread: no heap allocation in process(), with a
// model, without one, and while a control thread swaps models under it;
// the output stays finite through the swaps; the parameter table is the
// contract's (ADR-0323 §3). The allocation counter is per thread, so the
// loader's own allocations (it builds networks) are not counted.
//
//   test_native_tonematch_rt
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "sonora/native/tonematch.h"
#include "sonora/tonematch/plugin_state.h"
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
using native::Tonematch;
namespace td = tonematch_test;

constexpr std::uint32_t kBlock = 128;

// One block of a 220 Hz tone, stereo in, through process(), counting heap
// calls on this thread only. Returns false on a non-finite sample.
bool block(Tonematch& p, std::uint32_t& phase) {
    static thread_local std::vector<float> l(kBlock), r(kBlock);
    for (std::uint32_t i = 0; i < kBlock; ++i, ++phase) {
        l[i] = 0.3f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 220.0 * phase / 48000.0));
        r[i] = l[i];
    }
    const float* in[2] = {l.data(), r.data()};
    float* out[2] = {l.data(), r.data()};
    t_counting = true;
    p.process(native::AudioBuffers{in, out, nullptr, 2, 0, kBlock}, nullptr, 0, native::Transport{});
    t_counting = false;
    for (std::uint32_t i = 0; i < kBlock; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) return false;
    return true;
}

int test_contract_params() {
    auto p = native::make_tonematch();
    const native::Descriptor& d = p->descriptor();
    CHECK(d.param_count == tonematch::kParamCount + 1);
    for (std::size_t k = 0; k < tonematch::kParamCount; ++k) {
        const tonematch::ParamSpec& s = tonematch::param_specs()[k];
        const native::ParamInfo& i = d.params[k + 1];
        CHECK(std::string(s.id) == i.id);
        CHECK(s.min == i.min && s.max == i.max && s.def == i.def);
        CHECK(s.stepped == (i.taper == native::Taper::Stepped));
    }
    return 0;
}

int test_no_alloc_steady() {
    for (int with_model = 0; with_model < 2; ++with_model) {
        auto p = native::make_tonematch();
        p->set_budget(native::tonematch::Budget{1e12, 1e12});
        std::string msg;
        if (with_model != 0) CHECK(p->load_models(td::nam("feather.nam"), nullptr, msg) == Tonematch::LoadResult::Ok);
        // Every stage in the path: gate on, EQ moving, cab in with a response.
        p->set_param(native::tonematch::kGate, -60.0f);
        p->set_param(native::tonematch::kEqHigh, 4.0f);
        p->set_param(native::tonematch::kCabIr, 1.0f);
        const std::vector<float> ir = {1.0f, 0.5f, 0.25f, 0.125f};
        CHECK(p->prepare(48000.0, kBlock, 2));
        CHECK(p->load_cab_ir(ir.data(), ir.size(), 48000.0));
        g_allocations = 0;
        std::uint32_t phase = 0;
        for (int b = 0; b < 400; ++b) {
            if (b == 200) p->set_param(native::tonematch::kEqLow, -6.0f);
            CHECK(block(*p, phase));
        }
        CHECK(g_allocations.load() == 0);
    }
    return 0;
}

// The control thread swaps between the feather model, the eco LSTM and no
// model while this thread renders: nothing allocated here, every sample
// finite, every load answered (Ok or Busy, never a crash or a hang).
int test_swap_under_audio() {
    auto p = native::make_tonematch();
    p->set_budget(native::tonematch::Budget{1e12, 1e12});
    const ampcab::NamModel feather = td::nam("feather.nam");
    const ampcab::NamModel eco = td::nam("lstm_1x16.nam");
    std::string msg;
    CHECK(p->load_models(feather, &eco, msg) == Tonematch::LoadResult::Ok);
    CHECK(p->prepare(48000.0, kBlock, 2));
    std::atomic<bool> stop{false};
    std::atomic<int> oks{0};
    std::thread loader([&] {
        std::string m;
        for (int k = 0; !stop.load(); ++k) {
            Tonematch::LoadResult r;
            if (k % 3 == 2) r = p->clear_model();
            else r = p->load_models(k % 3 == 0 ? eco : feather, nullptr, m);
            if (r == Tonematch::LoadResult::Ok) oks.fetch_add(1);
            std::this_thread::yield();
        }
    });
    g_allocations = 0;
    std::uint32_t phase = 0;
    bool finite = true;
    // Progress-bounded, not timed: render until the loader has swapped a
    // number of times (each Ok is a hand-over the audio thread took), with
    // a block cap so a stuck loader fails rather than hangs.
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
    if (fails == 0) std::printf("native_tonematch_rt: ok\n");
    return fails == 0 ? 0 : 1;
}
