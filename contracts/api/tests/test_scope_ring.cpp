// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor's scope ring (ADR-0354 §2, layout 14): pairs come back
// in order across the wrap, a reader gets at most what it asked for and only
// the current source's pairs, pairs overwritten while it copied are dropped
// instead of handed out torn, the ring sits where state_monitor.h says in a
// block StateWriter laid out, and a reader thread racing the writer never
// sees a pair out of order (run under TSan in the quality checks).
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/fake_scope_writer.h"
#include "sonora/api/scope_ring.h"
#include "sonora/api/state_block.h"
#include "sonora/api/state_monitor.h"
#include "sonora/api/state_view.h"

using namespace sonora::api;
using sonora::api::testing::FakeScopeWriter;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "lock-free pairs");
static_assert(sizeof(ScopeRing) == 64 + 8 * kScopeRingPairs, "64 KiB of pairs and a header");
static_assert(alignof(ScopeRing) == 64, "on a cache line");
static_assert(sizeof(MonitorTapState) % 64 == 0, "tap is whole cache lines");

std::unique_ptr<ScopeRing> fresh_ring() {
    auto ring = std::make_unique<ScopeRing>();
    ring->write_count.store(0);
    ring->generation_start.store(0);
    ring->generation.store(0);
    ring->source_kind.store(0);
    ring->source_id.store(0);
    for (auto& p : ring->pairs) p.store(0);
    return ring;
}

// Pair i carries (i, -i), so order and pairing are visible.
void write_counting(ScopeRing& ring, std::uint64_t from, std::uint64_t n) {
    for (std::uint64_t i = from; i < from + n; ++i) {
        const ScopePair p{static_cast<float>(i), -static_cast<float>(i)};
        scope_ring_write(ring, &p, 1);
    }
}

void empty_ring_gives_nothing() {
    auto ring = fresh_ring();
    std::vector<ScopePair> out(kScopeReadMaxPairs);
    CHECK(copy_latest(*ring, out.data(), out.size()) == 0);
}

void newest_pairs_in_order_across_the_wrap() {
    auto ring = fresh_ring();
    const std::uint64_t total = kScopeRingPairs * 3 + 123;
    write_counting(*ring, 0, total);
    std::vector<ScopePair> out(kScopeReadMaxPairs);
    const std::size_t n = copy_latest(*ring, out.data(), out.size());
    CHECK(n == kScopeReadMaxPairs);
    bool ordered = true;
    for (std::size_t k = 0; k < n; ++k) {
        const float want = static_cast<float>(total - n + k);
        ordered = ordered && out[k].left == want && out[k].right == -want;
    }
    CHECK(ordered);
    // Asking for more than the ring holds gives the ring.
    std::vector<ScopePair> all(kScopeRingPairs + 10);
    // The oldest slot is the next one written, so it is never handed out.
    CHECK(copy_latest(*ring, all.data(), all.size()) == kScopeRingPairs - 1);
    CHECK(all[0].left == static_cast<float>(total - kScopeRingPairs + 1));
}

void only_the_current_source() {
    auto ring = fresh_ring();
    write_counting(*ring, 0, 500);
    scope_ring_switch(*ring, 7, MonitorSourceKind::Track, 3);
    write_counting(*ring, 500, 40);
    std::vector<ScopePair> out(kScopeReadMaxPairs);
    std::uint32_t gen = 0;
    const std::size_t n = copy_latest(*ring, out.data(), out.size(), &gen);
    CHECK(gen == 7);
    CHECK(n == 40);
    CHECK(out[0].left == 500.0f);
    CHECK(ring->source_kind.load() == static_cast<std::uint32_t>(MonitorSourceKind::Track));
    CHECK(ring->source_id.load() == 3);
}

// The slot of the pair after the newest may be in the middle of being
// overwritten while a reader copies (pair_ring.h): a reader asking for the
// whole ring never gets that oldest pair, and gets every newer one.
void the_slot_being_written_is_dropped() {
    auto ring = fresh_ring();
    write_counting(*ring, 0, kScopeRingPairs);
    std::vector<float> got(2 * kScopeRingPairs);
    std::uint64_t first = 0;
    const std::size_t n = sonora::pair_ring_copy(ring->pairs, kScopeRingPairs, ring->write_count,
                                                 0, got.data(), kScopeRingPairs, &first);
    CHECK(n == kScopeRingPairs - 1);
    CHECK(first == 1);
    CHECK(got[0] == 1.0f && got[1] == -1.0f);
    CHECK(got[2 * (n - 1)] == static_cast<float>(kScopeRingPairs - 1));
}

void lives_in_the_state_block() {
    const uint32_t tracks = 4, buses = 2;
    StateBlockMemory mem(tracks, buses);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), tracks, tracks, 10'000'000, buses));
    ScopeRing* ring = state_scope_ring(mem.data(), tracks, buses);
    CHECK(w.scope_ring() == ring);
    CHECK(reinterpret_cast<std::uintptr_t>(ring) % 64 == 0);
    CHECK(reinterpret_cast<unsigned char*>(ring) + sizeof(ScopeRing) ==
          static_cast<unsigned char*>(mem.data()) + mem.bytes());
    CHECK(ring->source_kind.load() == static_cast<std::uint32_t>(MonitorSourceKind::Off));
    CHECK(ring->write_count.load() == 0);

    StateView view;
    std::string error;
    CHECK(view.attach(mem.data(), mem.bytes(), error));
    CHECK(view.scope_ring() == ring);
    CHECK(view.monitor_tap().integrated == -200.0f);
    CHECK(view.monitor_tap().correlation == 2.0f);

    MeterFields m;
    m.integrated = -23.0f;
    m.correlation = -1.0f;
    w.publish_monitor_tap(m);
    CHECK(view.monitor_tap().integrated == -23.0f);
    CHECK(view.monitor_tap().correlation == -1.0f);

    FakeScopeWriter fake(*ring, 96000);
    CHECK(ring->decimation.load() == 8);
    CHECK(ring->sample_rate.load() == 96000);
    fake.select(MonitorSourceKind::Master, 0);
    fake.write_sine(300, 750.0f, -1.0f);
    std::vector<ScopePair> out(kScopeReadMaxPairs);
    const std::size_t n = copy_latest(*view.scope_ring(), out.data(), out.size());
    CHECK(n == 300);
    CHECK(out[17].left == fake.left_at(17, 750.0f));
    CHECK(out[17].right == -out[17].left);
}

void decimation_follows_the_rate() {
    CHECK(scope_decimation(44100) == 4);
    CHECK(scope_decimation(48000) == 4);
    CHECK(scope_decimation(88200) == 7);
    CHECK(scope_decimation(96000) == 8);
    CHECK(scope_decimation(192000) == 16);
    CHECK(scope_decimation(8000) == 1);
    CHECK(scope_decimation(0) == 1);
}

// The writer never waits: a reader thread copying continuously still sees
// each copy strictly consecutive, whatever it lost in between.
void reader_racing_the_writer() {
    auto ring = fresh_ring();
    std::atomic<bool> done{false};
    std::atomic<int> broken{0};
    std::thread reader([&]() {
        std::vector<ScopePair> out(kScopeReadMaxPairs);
        while (!done.load(std::memory_order_acquire)) {
            const std::size_t n = copy_latest(*ring, out.data(), out.size());
            for (std::size_t k = 1; k < n; ++k) {
                if (out[k].left != out[k - 1].left + 1.0f || out[k].right != -out[k].left) {
                    broken.fetch_add(1);
                    break;
                }
            }
        }
    });
    // Below 2^24 so every index is exact in a float.
    write_counting(*ring, 0, 4'000'000);
    done.store(true, std::memory_order_release);
    reader.join();
    CHECK(broken.load() == 0);
}

}  // namespace

int main() {
    empty_ring_gives_nothing();
    newest_pairs_in_order_across_the_wrap();
    only_the_current_source();
    the_slot_being_written_is_dropped();
    lives_in_the_state_block();
    decimation_follows_the_rate();
    reader_racing_the_writer();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("scope ring: ok");
    return 0;
}
