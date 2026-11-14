// SPDX-License-Identifier: GPL-3.0-or-later
// The audio-thread tap (ADR-0124 §7): samples survive the rings in both
// directions, a short ring is counted not waited on, and the audio side
// never allocates.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "sonora/ltc/ltc.h"
#include "sonora/ltc/ltc_tap.h"

namespace {
std::atomic<std::uint64_t> g_allocations{0};
}
void* operator new(std::size_t n) {
    ++g_allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

using namespace sonora;
using namespace sonora::ltc;

int main() {
    // Output ring -> input ring, as a loopback cable would: the decoder
    // reads back the frames the encoder wrote.
    LtcTap tap(1 << 15);
    LtcEncoder enc(48000, LtcRate::Fps25);
    LtcDecoder dec(48000, LtcRate::Fps25);
    LtcTime next;
    next.s = 5;
    std::vector<float> block(1024), got(1024);
    LtcDecoded decoded;
    std::size_t good = 0;
    LtcTime last;
    std::uint64_t allocs_audio = 0;
    for (int i = 0; i < 200; ++i) {
        next = enc.render(next, Span<float>{block.data(), block.size()});
        CHECK(tap.sink().write(Span<const float>{block.data(), block.size()}) == block.size());
        const std::uint64_t before = g_allocations.load();
        tap.pull_output(got.data(), got.size());
        tap.push_input(got.data(), got.size());
        allocs_audio += g_allocations.load() - before;
        for (;;) {
            const std::size_t n = tap.source().read(Span<float>{got.data(), got.size()});
            if (n == 0) break;
            dec.feed(Span<const float>{got.data(), n}, decoded);
            for (std::size_t k = 0; k < decoded.count; ++k) {
                last = decoded.time[k];
                ++good;
            }
        }
    }
    CHECK(allocs_audio == 0);
    CHECK(good > 80 && good + 2 >= 200u * 1024u / 1920u);
    CHECK(last.s >= 5);
    CHECK(tap.overruns() == 0 && tap.underruns() == 0);

    // Empty output ring: silence, counted.
    LtcTap t2(1024);
    std::vector<float> dst(256, 1.0f);
    t2.pull_output(dst.data(), dst.size());
    CHECK(dst[0] == 0.0f && dst[255] == 0.0f);
    CHECK(t2.underruns() == 1);

    // Full input ring: the audio thread never blocks, the loss is counted.
    std::vector<float> big(4096, 0.5f);
    t2.push_input(big.data(), big.size());
    CHECK(t2.overruns() == 1);
    std::puts("ltc_tap ok");
    return 0;
}
