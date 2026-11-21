// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan §7 tests 6 and 11 and the harness's latency, non-finite and
// denormal rows: the output is bit-identical whatever the host block size
// (play = bounce), process() never touches the heap after prepare(), the
// declared latency is the measured one at every rate and quality, and no
// input makes the output non-finite.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "check.h"
#include "signals.h"

namespace {
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace sonora::tonaltrim;
using namespace tt_test;

namespace {

const char* name(Quality q) { return q == Quality::High ? "High" : "Live"; }

// Music-like enough to keep every corrector busy: pink, a wandering
// resonance, kick-like low bursts and a few silences.
Stereo busy_signal(double rate, double seconds) {
    const std::size_t n = static_cast<std::size_t>(seconds * rate);
    Stereo s(n);
    Pink pl(3), pr(4);
    double phase = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = i / rate;
        const double f = 1500.0 + 1200.0 * std::sin(2 * kPi * 0.2 * t);
        phase += 2 * kPi * f / rate;
        const double kick = std::fmod(t, 0.5) < 0.06 ? std::sin(2 * kPi * 55.0 * t) * 0.6 : 0.0;
        const double gate = std::fmod(t, 7.0) > 6.5 ? 0.0 : 1.0;
        s.l[i] = static_cast<float>(gate * (pl.next() + 0.15 * std::sin(phase) + kick));
        s.r[i] = static_cast<float>(gate * (pr.next() + 0.05 * std::sin(phase) + kick));
    }
    return s;
}

// Renders with the given block pattern; changes the settings at 64000 and
// 160000 samples (multiples of every fixed size used, so each run makes the
// change between the same two hops).
Stereo render(const Stereo& in, Quality q, const std::function<std::uint32_t()>& blocks) {
    TonalTrimCore core;
    core.prepare(48000.0, 2, q);
    Params p;
    p.depth = 1.0;
    core.set_params(p);
    std::size_t done_at = 0;
    const std::size_t marks[] = {64000, 160000};
    std::size_t next_mark = 0;
    // The runner asks for the next size; cut it at the next mark.
    auto cut = [&]() -> std::uint32_t {
        std::uint32_t len = blocks();
        if (next_mark < 2 && done_at + len > marks[next_mark])
            len = static_cast<std::uint32_t>(marks[next_mark] - done_at);
        return len;
    };
    Stereo out;
    run(core, in, out, cut, [&](std::size_t done) {
        done_at = done;
        if (next_mark < 2 && done == marks[next_mark]) {
            Params c = p;
            c.mid_side = next_mark == 0;
            c.tonal_weight = next_mark == 0 ? 0.2 : 0.8;
            core.set_params(c);
            ++next_mark;
        }
    });
    return out;
}

// 6. Blocks of 32, 64, 128, 512, 1000 and random sizes: memcmp-identical.
int block_size_independent(Quality q) {
    const double seconds = dsp_quick() ? 8.0 : 20.0;
    const Stereo in = busy_signal(48000.0, seconds);
    const Stereo ref = render(in, q, fixed(128));
    const std::uint32_t sizes[] = {32, 64, 512, 1000};
    for (std::uint32_t bs : sizes) {
        const Stereo o = render(in, q, fixed(bs));
        CHECK(std::memcmp(o.l.data(), ref.l.data(), ref.l.size() * sizeof(float)) == 0);
        CHECK(std::memcmp(o.r.data(), ref.r.data(), ref.r.size() * sizeof(float)) == 0);
    }
    Rng rng(9);
    const Stereo o = render(in, q, [&rng] { return 1 + static_cast<std::uint32_t>(rng.uniform() * 1500); });
    CHECK(std::memcmp(o.l.data(), ref.l.data(), ref.l.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(o.r.data(), ref.r.data(), ref.r.size() * sizeof(float)) == 0);
    double moved = 0.0;
    for (std::size_t i = 0; i < in.l.size(); ++i) moved = std::max(moved, std::fabs(double(ref.l[i])));
    CHECK(moved > 0.0);
    std::printf("determinism %s: %.0f s, blocks 32/64/128/512/1000/random bit-identical\n", name(q), seconds);
    return 0;
}

// 11. No heap call from process()/set_params() after prepare(), across
// mode switches, silence and odd block sizes.
int no_allocation_after_prepare() {
    TonalTrimCore core;
    CHECK(core.prepare(48000.0, 2, Quality::High));
    const Stereo in = busy_signal(48000.0, 2.0);
    Stereo out(in.l.size());
    const long before = g_allocations.load();
    std::size_t done = 0;
    std::uint32_t len = 1;
    Params p;
    while (done < in.l.size()) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(len, in.l.size() - done));
        const float* i2[2] = {in.l.data() + done, in.r.data() + done};
        float* o2[2] = {out.l.data() + done, out.r.data() + done};
        core.process(i2, o2, n);
        done += n;
        len = (len * 7 + 3) % 1777 + 1;
        p.mid_side = !p.mid_side;
        p.depth = (done % 3) / 2.0;
        core.set_params(p);
    }
    core.reset();
    const long after = g_allocations.load();
    std::printf("allocations in process/set_params/reset: %ld (bar 0)\n", after - before);
    CHECK(after == before);
    return 0;
}

// Latency: an impulse comes out exactly latency() samples later, at unity,
// at 44.1, 48 and 96 kHz in both qualities.
int latency_is_exact() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (Quality q : {Quality::Live, Quality::High}) {
            TonalTrimCore core;
            CHECK(core.prepare(rate, 2, q));
            // Depth 0: the gains stay 0 and the FIR is the bare delay; that
            // the delay is the same under any curve is the applier test's
            // linear-phase check.
            Params p;
            p.depth = 0.0;
            core.set_params(p);
            const std::size_t n = 16384;
            Stereo in(n), out;
            in.l[3000] = in.r[3000] = 0.5f;
            run(core, in, out, fixed(77));
            std::size_t at = 0;
            for (std::size_t i = 0; i < n; ++i)
                if (std::fabs(out.l[i]) > std::fabs(out.l[at])) at = i;
            std::printf("latency %s @ %.0f: declared %u, measured %zu, peak %.7f\n", name(q), rate,
                        core.latency(), at - 3000, double(out.l[at]));
            CHECK(at - 3000 == core.latency());
            CHECK(std::fabs(out.l[at] - 0.5f) < 1e-6f);
        }
    }
    Geometry g;
    CHECK(make_geometry(48000.0, Quality::Live, g) && g.latency == 256);
    CHECK(make_geometry(48000.0, Quality::High, g) && g.latency == 1280);
    return 0;
}

// NaN, Inf, huge and subnormal input: the output stays finite and the
// plugin recovers once the input is sane again.
int hostile_input_stays_finite() {
    TonalTrimCore core;
    CHECK(core.prepare(48000.0, 2, Quality::Live));
    Params p;
    p.depth = 1.0;
    core.set_params(p);
    Stereo in = busy_signal(48000.0, 3.0);
    for (std::size_t i = 20000; i < 30000; ++i) {
        in.l[i] = (i % 3 == 0) ? NAN : (i % 3 == 1 ? INFINITY : -INFINITY);
        in.r[i] = 3e38f;
    }
    for (std::size_t i = 60000; i < 90000; ++i) in.l[i] = in.r[i] = 1e-41f;  // subnormal floats
    Stereo out;
    run(core, in, out, fixed(64));
    for (std::size_t i = 0; i < out.l.size(); ++i) {
        CHECK(std::isfinite(out.l[i]));
        CHECK(std::isfinite(out.r[i]));
    }
    for (std::uint32_t b = 0; b < kBands; ++b) CHECK(std::isfinite(core.gains(0)[b]));
    std::printf("non-finite / subnormal input: output finite\n");
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += block_size_independent(Quality::Live);
    failures += block_size_independent(Quality::High);
    failures += no_allocation_after_prepare();
    failures += latency_is_exact();
    failures += hostile_input_stays_finite();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
