// SPDX-License-Identifier: GPL-3.0-or-later
//
// The telemetry region, version 2 (ADR-0272): the spectrum rings (wrap,
// overrun counted and never blocking, a lapped sample never returned, one
// writer thread against one reader thread for TSan), the wanted flag that
// gates the writer, the curves' own seqlock, and a version 1 reader
// refusing a version 2 region.
#include "sonora/plugin/telemetry.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <thread>
#include <vector>

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {
std::atomic<long> g_allocations{0};
}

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

using namespace sonora::plugin;

namespace {

struct Region {
    Region() : raw(static_cast<char*>(::operator new(telemetry_region_size() + kCacheLine))) {
        base = raw + (kCacheLine - reinterpret_cast<std::uintptr_t>(raw) % kCacheLine) % kCacheLine;
        telemetry_init(base, 2);
    }
    ~Region() { ::operator delete(raw); }
    char* raw;
    char* base;
};

// What every version 1 reader on main did: compare the version word with
// its own constant. A version 2 region must fail that comparison.
bool v1_reader_accepts(const void* base) {
    const auto* h = static_cast<const TelemetryHeader*>(base);
    return h->magic == kTelemetryMagic && h->version == 1;
}

void version_two() {
    Region r;
    CHECK(kTelemetryVersion == 2);
    CHECK(!v1_reader_accepts(r.base));
    uint32_t n = 0;
    CHECK(telemetry_header_valid(r.base, n));
    // And the other way: a region a version 1 engine made is refused here.
    reinterpret_cast<TelemetryHeader*>(r.base)->version = 1;
    CHECK(!telemetry_header_valid(r.base, n));
    // Both rings and the wanted flag sit inside the block (16 blocks of
    // about 17 KB: the 256 KB per host of ADR-0272).
    CHECK(sizeof(TelemetryBlock) >= 2 * kSpectrumRingSamples * sizeof(float));
    CHECK(telemetry_region_size() < 320u * 1024u);
}

void push_n(SpectrumRing& ring, float first, uint32_t n) {
    std::vector<float> l(n), rr(n);
    for (uint32_t i = 0; i < n; ++i) {
        l[i] = first + static_cast<float>(i);
        rr[i] = l[i];
    }
    const float* ch[2] = {l.data(), rr.data()};
    ring.push(ch, 2, n);
}

void wrap_and_overrun() {
    Region r;
    SpectrumRing& ring = telemetry_block(r.base, 0)->spectrum_pre;
    std::vector<float> out(kSpectrumRingSamples);
    uint32_t cursor = 0, lost = 0;
    CHECK(ring.read(cursor, out.data(), kSpectrumRingSamples, lost) == 0);
    // 1500 then 1500: the second block wraps the ring; all 3000 are read in
    // two reads with nothing lost, in order.
    push_n(ring, 0.0f, 1500);
    CHECK(ring.read(cursor, out.data(), kSpectrumRingSamples, lost) == 1500 && lost == 0);
    CHECK(out[0] == 0.0f && out[1499] == 1499.0f);
    push_n(ring, 1500.0f, 1500);
    CHECK(ring.read(cursor, out.data(), kSpectrumRingSamples, lost) == 1500 && lost == 0);
    CHECK(out[0] == 1500.0f && out[1499] == 2999.0f);
    // The writer laps the reader: 5000 samples while nobody reads. The
    // newest ring's worth is read, the rest counted, nothing blocked.
    push_n(ring, 3000.0f, 2500);
    push_n(ring, 5500.0f, 2500);
    const uint32_t got = ring.read(cursor, out.data(), kSpectrumRingSamples, lost);
    CHECK(got == kSpectrumRingSamples);
    CHECK(lost == 5000 - kSpectrumRingSamples);
    CHECK(out[got - 1] == 7999.0f && out[0] == 7999.0f - (got - 1));
    // One block longer than the ring keeps its newest samples.
    push_n(ring, 10000.0f, kSpectrumRingSamples + 100);
    lost = 0;
    CHECK(ring.read(cursor, out.data(), kSpectrumRingSamples, lost) == kSpectrumRingSamples);
    CHECK(out[kSpectrumRingSamples - 1] == 10000.0f + kSpectrumRingSamples + 99);
    CHECK(lost == 100);
    // Fewer wanted than waiting: the newest `max`, the rest counted.
    push_n(ring, 0.0f, 300);
    lost = 0;
    CHECK(ring.read(cursor, out.data(), 100, lost) == 100 && lost == 200 && out[99] == 299.0f);
}

void non_finite_and_mono_sum() {
    Region r;
    SpectrumRing& ring = telemetry_block(r.base, 1)->spectrum_post;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    float a[3] = {1.0f, nan, 0.5f}, b[3] = {3.0f, 0.0f, -0.5f};
    const float* ch[2] = {a, b};
    CHECK(ring.push(ch, 2, 3) == 1);
    float out[3];
    uint32_t cursor = 0, lost = 0;
    CHECK(ring.read(cursor, out, 3, lost) == 3);
    CHECK(out[0] == 2.0f && out[1] == 0.0f && out[2] == 0.0f);
    // A scribbled sample word reads 0, never NaN.
    ring.samples[3].store(nan);
    ring.written.store(4);
    ring.claimed.store(4);
    CHECK(ring.read(cursor, out, 3, lost) == 1 && out[0] == 0.0f);
    // A scribbled index "ahead" of the reader resynchronises, never indexes.
    ring.written.store(0);
    CHECK(ring.read(cursor, out, 3, lost) == 0 && cursor == 0);
}

void wanted_gates_the_writer() {
    Region r;
    TelemetryBlock* b = telemetry_block(r.base, 0);
    float x[64] = {};
    const float* ch[1] = {x};
    b->push_spectrum(false, ch, 1, 64);
    CHECK(b->spectrum_pre.written.load() == 0);  // editor closed: not written
    b->spectrum_wanted.store(1);
    b->push_spectrum(false, ch, 1, 64);
    b->push_spectrum(true, ch, 1, 64);
    CHECK(b->spectrum_pre.written.load() == 64 && b->spectrum_post.written.load() == 64);
    b->spectrum_wanted.store(0);
    b->push_spectrum(true, ch, 1, 64);
    CHECK(b->spectrum_post.written.load() == 64);
}

// A curve written alone (the control thread's way) is read with meters
// that were never written, and counts in the sequence.
void curve_without_meters() {
    Region r;
    TelemetryBlock* b = telemetry_block(r.base, 0);
    float c[4] = {1, 2, 3, 4};
    b->set_curve(0, c, 4);
    TelemetrySnapshot s;
    CHECK(b->read(s) && s.sequence == 1 && s.meter_mask == 0 && s.curve_points[0] == 4);
    b->begin_write();
    b->set_meter(kMeterSlotGainReduction, 3.0f);
    b->end_write();
    CHECK(b->read(s) && s.sequence == 2 && s.meters[0] == 3.0f && s.curves[0][3] == 4.0f);
}

// The nodes ride the curves' seqlock: a round trip, the cap, a scribbled
// count refused, a non-finite place read as 0.
void nodes() {
    Region r;
    TelemetryBlock* b = telemetry_block(r.base, 1);
    TelemetryNode in[kMaxTelemetryNodes + 4];
    for (uint32_t i = 0; i < kMaxTelemetryNodes + 4; ++i) {
        in[i].kind = static_cast<uint32_t>(TelemetryNodeKind::Ceiling);
        in[i].band = int32_t(i);
        in[i].x_param = 5;
        in[i].on_param = -1;
        in[i].x = float(i);
        in[i].y = -1.0f;
    }
    in[1].y = std::numeric_limits<float>::infinity();
    b->set_nodes(in, kMaxTelemetryNodes + 4);
    TelemetrySnapshot s;
    CHECK(b->read(s) && s.sequence == 1 && s.node_count == kMaxTelemetryNodes);
    CHECK(s.nodes[3].band == 3 && s.nodes[3].x_param == 5 && s.nodes[3].on_param == -1 && s.nodes[3].x == 3.0f &&
          s.nodes[3].kind == kLastTelemetryNodeKind);
    CHECK(s.nodes[1].y == 0.0f && b->rejected.load() == 1);
    b->set_nodes(nullptr, 3);
    CHECK(b->read(s) && s.node_count == 0);
    b->node_count.store(kMaxTelemetryNodes + 1);
    CHECK(!b->read(s));
}

// One audio thread writing blocks of a ramp, one control thread reading:
// every sample read is the successor of the one before it, or the reader
// counted the gap as lost. Run under TSan on main (ADR-0272 §7).
void two_threads() {
    Region r;
    SpectrumRing& ring = telemetry_block(r.base, 0)->spectrum_pre;
    constexpr uint32_t kBlocks = 20000, kFrames = 64;
    std::atomic<bool> done{false};
    std::thread writer([&] {
        float x[kFrames];
        const float* ch[1] = {x};
        uint32_t next = 0;
        for (uint32_t b = 0; b < kBlocks; ++b) {
            // Values stay exact in a float below 2^24.
            for (uint32_t i = 0; i < kFrames; ++i) x[i] = static_cast<float>((next + i) % 4000000u);
            next += kFrames;
            ring.push(ch, 1, kFrames);
        }
        done.store(true, std::memory_order_release);
    });
    std::vector<float> out(kSpectrumRingSamples);
    uint32_t cursor = 0, lost = 0;
    uint64_t seen = 0, broken = 0;
    float last = -1.0f;
    uint32_t last_lost = 0;
    bool finished = false;
    while (!finished) {
        finished = done.load(std::memory_order_acquire);
        const uint32_t n = ring.read(cursor, out.data(), 512, lost);
        for (uint32_t i = 0; i < n; ++i) {
            const float expected = lost != last_lost && i == 0 ? out[0] : last + 1.0f;
            if (last >= 0.0f && out[i] != expected) ++broken;
            last = out[i];
        }
        last_lost = lost;
        seen += n;
    }
    writer.join();
    CHECK(broken == 0);
    CHECK(seen + lost == uint64_t(kBlocks) * kFrames);
    CHECK(seen > 0);
}

void no_allocation() {
    Region r;
    TelemetryBlock* b = telemetry_block(r.base, 0);
    b->spectrum_wanted.store(1);
    float x[256] = {};
    const float* ch[2] = {x, x};
    const long before = g_allocations.load();
    for (int i = 0; i < 1000; ++i) {
        b->push_spectrum(false, ch, 2, 256);
        b->push_spectrum(true, ch, 2, 256);
    }
    CHECK(g_allocations.load() == before);
}

}  // namespace

int main() {
    version_two();
    wrap_and_overrun();
    non_finite_and_mono_sum();
    wanted_gates_the_writer();
    curve_without_meters();
    nodes();
    two_threads();
    no_allocation();
    if (failures == 0) std::printf("telemetry spectrum: ok\n");
    return failures == 0 ? 0 : 1;
}
