// SPDX-License-Identifier: GPL-3.0-or-later
//
// The preview voice on its own (ADR-0275): it plays a posted slot into the
// monitor bus without allocating, ends Finished / Replaced / Stopped /
// Recording through its ring, and the producer never gets the slot the
// audio thread holds.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "sonora/loop_preview/preview_voice.h"

namespace {
thread_local bool t_counting = false;
std::atomic<long> g_allocations{0};
void* counted(std::size_t n) {
    if (t_counting) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t n) { return counted(n); }
void* operator new[](std::size_t n) { return counted(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

using sonora::api::LoopPreviewEnd;
using sonora::loop_preview::PreviewVoice;
using sonora::loop_preview::VoiceEnd;

namespace {

constexpr std::uint32_t kRate = 8000;
constexpr std::uint32_t kBlock = 256;

int post(PreviewVoice& v, float value, std::int64_t frames, float gain, std::uint32_t id) {
    std::uint32_t withdrawn = 0;
    const int slot = v.writable_slot(withdrawn);
    for (std::int64_t i = 0; i < frames; ++i) {
        v.channel(slot, 0)[i] = value;
        v.channel(slot, 1)[i] = -value;
    }
    v.post_start(slot, frames, gain, id);
    return slot;
}

bool next_end(PreviewVoice& v, std::uint32_t id, LoopPreviewEnd why) {
    VoiceEnd e;
    return v.pop_end(e) && e.id == id && e.why == static_cast<std::uint32_t>(why);
}

int plays_without_allocating() {
    PreviewVoice v(kRate, 2);
    CHECK(v.capacity_frames() == 2 * kRate);
    post(v, 1.0f, 1000, 0.5f, 7);
    std::vector<float> l(kBlock, 0.25f), r(kBlock, 0.0f);
    long before = g_allocations.load();
    t_counting = true;
    int blocks = 0;
    v.process(l.data(), r.data(), kBlock, false);
    const bool sounding = v.sounding();
    for (blocks = 1; v.sounding() && blocks < 100; ++blocks) {
        v.process(l.data(), r.data(), kBlock, false);
    }
    t_counting = false;
    CHECK(g_allocations.load() == before);
    CHECK(sounding);
    CHECK(blocks == 4);  // 1000 frames in blocks of 256
    // summed into what the session mix left there, at the gain
    // four blocks summed into the same buffer, each at 0.5
    CHECK(l[0] == 2.25f);
    CHECK(l[kBlock - 1] == 1.75f);  // the last block holds 1000 - 768 frames
    CHECK(next_end(v, 7, LoopPreviewEnd::Finished));
    VoiceEnd none;
    CHECK(!v.pop_end(none));
    return 0;
}

int sums_at_gain() {
    PreviewVoice v(kRate, 1);
    post(v, 1.0f, 100, 0.5f, 1);
    std::vector<float> l(kBlock, 0.25f), r(kBlock, 0.0f);
    v.process(l.data(), r.data(), kBlock, false);
    CHECK(l[0] == 0.75f);
    CHECK(r[99] == -0.5f);
    CHECK(l[100] == 0.25f);  // the loop ended at its last frame
    CHECK(r[100] == 0.0f);
    CHECK(next_end(v, 1, LoopPreviewEnd::Finished));
    return 0;
}

int recording_ends_it_in_the_same_period() {
    PreviewVoice v(kRate, 1);
    post(v, 1.0f, 4000, 1.0f, 3);
    std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
    v.process(l.data(), r.data(), kBlock, false);
    std::vector<float> l2(kBlock, 0.0f), r2(kBlock, 0.0f);
    v.process(l2.data(), r2.data(), kBlock, true);
    CHECK(l2[0] == 0.0f);  // nothing under the take
    CHECK(!v.sounding());
    CHECK(next_end(v, 3, LoopPreviewEnd::Recording));
    // a start taken while recording never sounds either
    post(v, 1.0f, 4000, 1.0f, 4);
    v.process(l2.data(), r2.data(), kBlock, true);
    CHECK(l2[0] == 0.0f);
    CHECK(next_end(v, 4, LoopPreviewEnd::Recording));
    return 0;
}

int replace_and_stop() {
    PreviewVoice v(kRate, 1);
    std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
    const int a = post(v, 1.0f, 4000, 1.0f, 1);
    v.process(l.data(), r.data(), kBlock, false);
    const int b = post(v, 2.0f, 4000, 1.0f, 2);
    CHECK(a != b);  // the held slot is never written
    std::fill(l.begin(), l.end(), 0.0f);
    v.process(l.data(), r.data(), kBlock, false);
    CHECK(l[0] == 2.0f);
    CHECK(next_end(v, 1, LoopPreviewEnd::Replaced));
    CHECK(v.post_end(LoopPreviewEnd::Stopped) == 0);
    v.process(l.data(), r.data(), kBlock, false);
    CHECK(next_end(v, 2, LoopPreviewEnd::Stopped));
    return 0;
}

int an_untaken_start_is_withdrawn() {
    PreviewVoice v(kRate, 1);
    std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
    const int a = post(v, 1.0f, 4000, 1.0f, 1);
    v.process(l.data(), r.data(), kBlock, false);  // holds a
    const int b = post(v, 1.0f, 4000, 1.0f, 2);    // not taken yet
    std::uint32_t withdrawn = 0;
    const int c = v.writable_slot(withdrawn);
    CHECK(withdrawn == 2);
    CHECK(c == b);
    CHECK(c != a);
    v.post_start(c, 10, 1.0f, 3);
    CHECK(v.post_end(LoopPreviewEnd::Closed) == 3);
    v.process(l.data(), r.data(), kBlock, false);
    CHECK(next_end(v, 1, LoopPreviewEnd::Closed));
    return 0;
}

}  // namespace

int main() {
    if (plays_without_allocating() != 0) return 1;
    if (sums_at_gain() != 0) return 1;
    if (recording_ends_it_in_the_same_period() != 0) return 1;
    if (replace_and_stop() != 0) return 1;
    if (an_untaken_start_is_withdrawn() != 0) return 1;
    std::puts("preview_voice: ok");
    return 0;
}
