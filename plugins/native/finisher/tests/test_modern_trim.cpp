// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Level trim (ADR-0356 section 17; plan finisher.role_rack
// 11e, test 6, 7 and the trim half of 8):
//   - the stage alone: gain = the setting within 0.05 dB at -12, -3, +6 on a
//     sine, monotone, 0 does not write the buffer, a step is a 20 ms glide,
//     no allocation, non-finite input reads silence;
//   (6) through the Master: the integrated loudness follows `trim` 1:1
//       (0.05 dB) with `level_match` on and with `match` on (both measure
//       before it, so neither gives it back); the ceiling on holds at +6;
//       the ceiling off with trim <= 0 never exceeds the trim-0 peak;
//   (7) with `loud` 0 and 100 the loudness is monotone in `trim`.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>

#include "check.h"
#include "master_tail_fixture.h"
#include "sonora/finisher/modern/trim.h"

namespace {
std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (g_counting.load(std::memory_order_relaxed)) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace tail_test;
using namespace sonora::native::finisher_params;
namespace m = sonora::finisher::modern;

namespace {

void run_in_place(m::TrimStage& s, Planar& x, const std::vector<float>& trims) {
    for (std::size_t at = 0, b = 0; at < x[0].size(); at += kBlock, ++b) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        float* io[2] = {x[0].data() + at, x[x.size() - 1].data() + at};
        s.process(io, n, trims[std::min(b, trims.size() - 1)]);
    }
}

int test_stage() {
    double last = -1e9;
    for (float db : {-12.0f, -6.0f, -3.0f, -0.5f, 0.5f, 3.0f, 6.0f}) {
        m::TrimStage s;
        s.prepare(kRate, 2);
        const Planar x = sine(1000.0, 0.25, 0.5);
        Planar y = x;
        run_in_place(s, y, {db});
        const double g = gain_db(y, x, 4800);
        std::printf("  trim %+.1f dB: measured %+.4f dB\n", db, g);
        CHECK(std::fabs(g - db) <= 0.05 && g > last);
        last = g;
    }
    // 0 does not write the buffer; back at 0 after a use, untouched again.
    m::TrimStage s;
    s.prepare(kRate, 2);
    Planar x = sine(300.0, 0.5, 1.0);
    x[0][3] = std::numeric_limits<float>::quiet_NaN();
    Planar y = x;
    run_in_place(s, y, {0.0f});
    for (std::size_t c = 0; c < 2; ++c) CHECK(std::memcmp(y[c].data(), x[c].data(), x[c].size() * 4) == 0);
    x = sine(300.0, 0.5, 1.0);
    y = x;
    std::vector<float> trims(188, 0.0f);
    for (std::size_t b = 10; b < 40; ++b) trims[b] = b < 25 ? -12.0f : 6.0f;
    g_allocations.store(0);
    g_counting.store(true);
    run_in_place(s, y, trims);
    g_counting.store(false);
    CHECK(g_allocations.load() == 0 && s.asleep());
    const std::size_t from = 45 * kBlock;
    for (std::size_t c = 0; c < 2; ++c)
        CHECK(std::memcmp(y[c].data() + from, x[c].data() + from, (x[c].size() - from) * 4) == 0);
    // A step glides: no sample of the output moves more than the sine's own
    // largest step at +6 dB (a jump of -12 -> +6 dB would be 8x the signal).
    double step = 0.0;
    for (std::size_t i = 1; i < y[0].size(); ++i)
        step = std::max(step, static_cast<double>(std::fabs(y[0][i] - y[0][i - 1])));
    const double own = 0.5 * std::pow(10.0, 0.3) * 2.0 * kPi * 300.0 / kRate;
    std::printf("  trim -12 -> +6 dB step: largest output step %.5f, the sine's own at +6 dB %.5f\n", step, own);
    CHECK(step <= own * 1.15);
    return 0;
}

// (6) through the Master: 1:1 with the matches on.
int test_follows_one_to_one() {
    const Planar x = pink_and_transients(2, 5.0);
    for (float match : {0.0f, 1.0f}) {
        auto ref = master(1.0f, 0.0f, 0.0f);
        ref->set_param(kMatch, match);
        CHECK(ref->param(kLevelMatch) == 1.0f);
        const double l0 = integrated_lufs(render(*ref, x), kSkip);
        const double p0 = sample_peak_db(render(*ref, x), kSkip);
        for (float db : {-12.0f, -3.0f, 6.0f}) {
            auto p = master(1.0f, 0.0f, db);
            p->set_param(kMatch, match);
            const Planar y = render(*p, x);
            const double l = integrated_lufs(y, kSkip);
            std::printf("  match %.0f, trim %+.0f dB: %+.3f LU against trim 0\n", match, db, l - l0);
            CHECK(std::fabs((l - l0) - db) <= 0.05);
            if (db <= 0.0f) CHECK(sample_peak_db(y, kSkip) <= p0 + 1e-6);
        }
    }
    auto held = master(1.0f, 0.0f, 6.0f, 1.0f);
    const double tp = true_peak_db(render(*held, x), kSkip);
    std::printf("  ceiling on at -1 dBTP, trim +6: true peak %+.2f dBTP\n", tp);
    CHECK(tp <= -1.0 + 0.1);
    return 0;
}

// (7) monotone in `trim` at `loud` 0 and 100.
int test_with_loud() {
    const Planar x = pink_and_transients(2, 4.0);
    for (float loud : {0.0f, 100.0f}) {
        double last = -1e9;
        for (float db = -12.0f; db <= 6.0f; db += 3.0f) {
            auto p = master(1.0f, 0.0f, db);
            p->set_param(kMasterLoud, loud);
            const double l = integrated_lufs(render(*p, x), kSkip);
            std::printf("  loud %.0f, trim %+.0f dB: %.2f LUFS\n", loud, db, l);
            CHECK(std::isfinite(l) && l > last);
            last = l;
        }
    }
    return 0;
}

}  // namespace

int main() {
    const int failed = test_stage() + test_follows_one_to_one() + test_with_loud();
    if (failed == 0) std::printf("test_native_finisher_modern_trim: pass\n");
    return failed == 0 ? 0 : 1;
}
