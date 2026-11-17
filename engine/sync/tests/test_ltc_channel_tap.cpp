// SPDX-License-Identifier: GPL-3.0-or-later
// The LTC channel tap on the audio thread (ADR-0124 §7, amendment of
// 2026-11-15): the chosen input reaches the ring and no other, an absent
// input is counted, the output waits for its cushion, plays, and goes
// silent again when the ring runs dry; the session's own outputs are left
// alone; and no block allocates. Under RTSan (the micro build's RT stage)
// the SONORA_RT process() calls are checked at run time too.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "sonora/sync/ltc_channel_tap.h"

namespace {
std::atomic<std::uint64_t> g_allocations{0};
int failures = 0;
}  // namespace

void* operator new(std::size_t n) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            ++failures;                                                              \
        }                                                                            \
    } while (0)

using sonora::backend::AudioBlock;
using sonora::backend::ProcessCallback;
using sonora::sync::LtcChannelTap;
using sonora::sync::LtcTapCallback;
namespace ltc = sonora::ltc;

namespace {

constexpr std::uint32_t kFrames = 64;
constexpr std::uint32_t kChannels = 4;

// A backend's period: every input channel holds its index + 1 times 0.01
// plus the sample's place, so a sample says which channel it came from.
struct Period {
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> in_ptr;
    std::vector<float*> out_ptr;

    Period() : in(kChannels, std::vector<float>(kFrames)), out(kChannels, std::vector<float>(kFrames)) {
        for (std::uint32_t c = 0; c < kChannels; ++c) {
            in_ptr.push_back(in[c].data());
            out_ptr.push_back(out[c].data());
        }
    }
    void fill(std::uint32_t block) {
        for (std::uint32_t c = 0; c < kChannels; ++c) {
            for (std::uint32_t i = 0; i < kFrames; ++i) {
                in[c][i] = 0.01f * static_cast<float>(c + 1) + 1e-6f * static_cast<float>(block * kFrames + i);
            }
        }
        for (auto& o : out) std::fill(o.begin(), o.end(), 0.25f);
    }
    AudioBlock block(std::uint32_t inputs = kChannels) const {
        return AudioBlock{in_ptr.data(), inputs, out_ptr.data(), kChannels, kFrames, 0, 0};
    }
};

// The session's place in the chain: writes every output, as the contract says.
class MixWriter final : public ProcessCallback {
public:
    void process(const AudioBlock& b) noexcept SONORA_RT override {
        ++calls;
        for (std::uint32_t c = 0; c < b.output_count; ++c) {
            for (std::uint32_t i = 0; i < b.nframes; ++i) b.outputs[c][i] = 0.5f;
        }
    }
    int calls = 0;
};

bool all(const std::vector<float>& v, float x) {
    for (float s : v) {
        if (s != x) return false;
    }
    return true;
}

void input_reaches_ring_and_only_it() {
    LtcChannelTap tap(4096, 256);
    Period p;
    std::vector<float> got(kFrames * 4);
    // Off: nothing is copied.
    p.fill(0);
    tap.process(p.block());
    CHECK(tap.rings().source().read(ltc::Span<float>{got.data(), got.size()}) == 0);

    tap.set_input(2);
    const std::uint64_t before = g_allocations.load();
    for (std::uint32_t b = 0; b < 3; ++b) {
        p.fill(b);
        tap.process(p.block());
    }
    CHECK(g_allocations.load() == before);
    const std::size_t n = tap.rings().source().read(ltc::Span<float>{got.data(), got.size()});
    CHECK(n == 3 * kFrames);
    bool channel_three = true;
    for (std::size_t i = 0; i < n; ++i) {
        const float want = 0.01f * static_cast<float>(3) + 1e-6f * static_cast<float>(i);
        if (got[i] != want) channel_three = false;
    }
    CHECK(channel_three);
    CHECK(tap.missing_input() == 0);
}

void absent_input_is_counted_not_read() {
    LtcChannelTap tap(4096, 256);
    Period p;
    p.fill(0);
    tap.set_input(3);
    // The backend gave two channels: in_4 is not in the block.
    tap.process(p.block(2));
    // A null buffer is not a connected channel either.
    p.in_ptr[3] = nullptr;
    tap.process(p.block());
    CHECK(tap.missing_input() == 2);
    float got[8];
    CHECK(tap.rings().source().read(ltc::Span<float>{got, 8}) == 0);
}

void output_waits_for_cushion_then_plays_then_rests() {
    constexpr std::size_t kCushion = 128;
    LtcChannelTap tap(4096, kCushion);
    Period p;
    tap.set_output(3);
    std::vector<float> ltc_samples(kCushion + kFrames, 0.75f);
    // Short of the cushion plus one period: the output stays silent and the
    // ring is left for later.
    tap.rings().sink().write(ltc::Span<const float>{ltc_samples.data(), kCushion});
    p.fill(0);
    tap.process(p.block());
    CHECK(all(p.out[3], 0.0f));
    CHECK(all(p.out[2], 0.25f));
    CHECK(tap.rings().output_queued() == kCushion);
    // Enough: it plays, and only out_4 carries it.
    tap.rings().sink().write(ltc::Span<const float>{ltc_samples.data(), kFrames});
    const std::uint64_t before = g_allocations.load();
    p.fill(1);
    tap.process(p.block());
    CHECK(all(p.out[3], 0.75f));
    CHECK(all(p.out[0], 0.25f));
    // It plays the ring down to empty.
    for (std::uint32_t b = 2; b <= 3; ++b) {
        p.fill(b);
        tap.process(p.block());
        CHECK(all(p.out[3], 0.75f));
    }
    CHECK(tap.rings().output_queued() == 0);
    // Half a period left: the rest of that block is silence, and the next
    // waits for a whole cushion again instead of stuttering.
    tap.rings().sink().write(ltc::Span<const float>{ltc_samples.data(), kFrames / 2});
    p.fill(4);
    tap.process(p.block());
    CHECK(p.out[3][0] == 0.75f && p.out[3][kFrames / 2 - 1] == 0.75f);
    CHECK(p.out[3][kFrames / 2] == 0.0f && p.out[3][kFrames - 1] == 0.0f);
    tap.rings().sink().write(ltc::Span<const float>{ltc_samples.data(), kFrames});
    p.fill(5);
    tap.process(p.block());
    CHECK(all(p.out[3], 0.0f));
    CHECK(tap.rings().output_queued() == kFrames);
    CHECK(g_allocations.load() == before);
}

// Review of #855: when the output starts (again), what is queued past the
// cushion is positions already passed in silence; the oldest are dropped so
// the LTC does not stay behind the session.
void start_drops_what_is_past_the_cushion() {
    constexpr std::size_t kCushion = 64;
    LtcChannelTap tap(4096, kCushion);
    tap.set_output(3);
    std::vector<float> stale(kFrames, 0.1f), fresh(kCushion + kFrames, 0.75f);
    tap.rings().sink().write(ltc::Span<const float>{stale.data(), stale.size()});
    tap.rings().sink().write(ltc::Span<const float>{fresh.data(), fresh.size()});
    Period p;
    p.fill(0);
    const std::uint64_t before = g_allocations.load();
    tap.process(p.block());
    CHECK(g_allocations.load() == before);
    CHECK(all(p.out[3], 0.75f));
    CHECK(tap.rings().output_queued() == kCushion);
    // More excess than one block may drop: silence until it is gone.
    LtcChannelTap big(1u << 15, kCushion);
    big.set_output(3);
    std::vector<float> lots(LtcChannelTap::kMaxDiscardPerBlock + kCushion + 2 * kFrames, 0.5f);
    big.rings().sink().write(ltc::Span<const float>{lots.data(), lots.size()});
    p.fill(1);
    big.process(p.block());
    CHECK(all(p.out[3], 0.0f));
    CHECK(big.rings().output_queued() == kCushion + 2 * kFrames);
    p.fill(2);
    big.process(p.block());
    CHECK(all(p.out[3], 0.5f));
    CHECK(big.rings().output_queued() == kCushion);
}

void output_off_drops_what_was_written() {
    LtcChannelTap tap(4096, 0);
    std::vector<float> stale(1000, 0.75f);
    tap.rings().sink().write(ltc::Span<const float>{stale.data(), stale.size()});
    Period p;
    p.fill(0);
    tap.process(p.block());
    CHECK(tap.rings().output_queued() == 0);
    CHECK(all(p.out[3], 0.25f));
}

void decorator_runs_session_then_tap() {
    LtcChannelTap tap(4096, 0);
    MixWriter mix;
    LtcTapCallback callback(mix, tap);
    tap.set_output(2);
    std::vector<float> ltc_samples(kFrames, -0.75f);
    tap.rings().sink().write(ltc::Span<const float>{ltc_samples.data(), kFrames});
    Period p;
    p.fill(0);
    const std::uint64_t before = g_allocations.load();
    static_cast<ProcessCallback&>(callback).process(p.block());
    CHECK(g_allocations.load() == before);
    CHECK(mix.calls == 1);
    CHECK(all(p.out[2], -0.75f));
    CHECK(all(p.out[1], 0.5f));
    CHECK(all(p.out[3], 0.5f));
}

}  // namespace

int main() {
    input_reaches_ring_and_only_it();
    absent_input_is_counted_not_read();
    output_waits_for_cushion_then_plays_then_rests();
    start_drops_what_is_past_the_cushion();
    output_off_drops_what_was_written();
    decorator_runs_session_then_tap();
    if (failures == 0) std::printf("ltc channel tap: ok\n");
    return failures == 0 ? 0 : 1;
}
