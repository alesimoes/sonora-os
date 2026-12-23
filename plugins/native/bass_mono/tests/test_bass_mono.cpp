// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono (ADR-0382), plan section 7: the mono fold, transparency,
// equal widths, the transition per slope against its analytic response,
// monotonic widths, the defaults, automation, mid untouched, and no heap
// call in process(). Stand-alone on purpose (the SDK and the plugin only),
// so it runs in the Portable and RTSan jobs as it is.
//
//   test_dsp_bass_mono
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

#include "sonora/native/bass_mono.h"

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

using namespace sonora::native;
namespace bm = sonora::native::bass_mono;

int g_failed = 0;

#define CHECK(cond, ...)                                                           \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond);   \
            std::fprintf(stderr, " " __VA_ARGS__);                                 \
            std::fprintf(stderr, "\n");                                            \
            ++g_failed;                                                            \
        }                                                                          \
    } while (0)

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;
// Gains are read over the last whole second (an integer number of cycles of
// every test tone), after the crossover has settled.
constexpr std::size_t kSettle = 9600;

struct Stereo {
    std::vector<float> l, r;
};

struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;

struct Ev {
    std::uint64_t frame;
    std::uint32_t index;
    float value;
};

std::unique_ptr<Processor> make(const Settings& s) {
    auto p = make_bass_mono();
    for (const Setting& x : s) p->set_param(x.index, x.value);
    CHECK(p->prepare(kFs, 512, 2));
    return p;
}

// Renders in blocks of `block` frames (not a multiple of the control block)
// with sample-accurate events; counts heap calls inside process() only.
Stereo render(Processor& p, const Stereo& in, const std::vector<Ev>& events = {}, std::uint32_t block = 100,
              long* allocations = nullptr) {
    Stereo out{std::vector<float>(in.l.size()), std::vector<float>(in.l.size())};
    std::vector<ParamEvent> pe;
    for (std::size_t pos = 0; pos < in.l.size(); pos += block) {
        const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.l.size() - pos));
        pe.clear();
        for (const Ev& e : events)
            if (e.frame >= pos && e.frame < pos + n) pe.push_back({static_cast<std::uint32_t>(e.frame - pos), e.index, e.value});
        const float* i[2] = {in.l.data() + pos, in.r.data() + pos};
        float* o[2] = {out.l.data() + pos, out.r.data() + pos};
        const long before = g_allocations.load();
        t_counting = true;
        p.process(AudioBuffers{i, o, nullptr, 2, 0, n}, pe.data(), static_cast<std::uint32_t>(pe.size()), Transport{});
        t_counting = false;
        if (allocations != nullptr) *allocations += g_allocations.load() - before;
    }
    return out;
}

Stereo noise(double seconds, float amp, std::uint32_t seed) {
    std::uint32_t x = seed;
    const auto next = [&] {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return amp * (static_cast<float>(x) / 2147483648.0f - 1.0f);
    };
    Stereo s{std::vector<float>(static_cast<std::size_t>(seconds * kFs)), {}};
    s.r.resize(s.l.size());
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        s.l[i] = next();
        s.r[i] = next();
    }
    return s;
}

// L = a sin, R = -a sin: a pure side signal of amplitude a.
Stereo side_tone(double f, float a, double seconds) {
    Stereo s{std::vector<float>(static_cast<std::size_t>(seconds * kFs)), {}};
    s.r.resize(s.l.size());
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        s.l[i] = a * static_cast<float>(std::sin(2.0 * kPi * f * static_cast<double>(i) / kFs));
        s.r[i] = -s.l[i];
    }
    return s;
}

double side_rms(const Stereo& s, std::size_t from) {
    double acc = 0.0;
    for (std::size_t i = from; i < s.l.size(); ++i) {
        const double v = 0.5 * (static_cast<double>(s.l[i]) - s.r[i]);
        acc += v * v;
    }
    return std::sqrt(acc / static_cast<double>(s.l.size() - from));
}

double db(double x) { return 20.0 * std::log10(x); }

Settings cfg(float freq, std::uint32_t slope, float wl, float wh) {
    return {{bm::kFreq, freq}, {bm::kSlope, static_cast<float>(slope)}, {bm::kWidthLow, wl}, {bm::kWidthHigh, wh}};
}

// |wL LP + wH HP| of the documented legs (sonora/native/side_crossover.h), t = f / f0.
double analytic(std::uint32_t slope, double wl, double wh, double t) {
    using C = std::complex<double>;
    const C s(0.0, t);
    const double r2 = std::sqrt(2.0);
    C h;
    switch (slope) {
    case 0: h = (wl + wh * s) / (1.0 + s); break;
    case 1: h = (1.0 - s) / ((1.0 + s) * (1.0 + s) * (1.0 + s)) * (wl - wh * s * s); break;
    case 2: h = (wl + wh * s * s * s) / ((1.0 + s) * (1.0 + s + s * s)); break;
    case 4: h = wh + (wl - wh) / ((1.0 + s) * (1.0 + s)); break;  // Clean, amendment 3
    default: h = (wl + wh * s * s * s * s) / ((1.0 + r2 * s + s * s) * (1.0 + r2 * s + s * s)); break;
    }
    return std::abs(h);
}

// 1: L'+R' == L+R for every setting, through odd-sized blocks.
void test_mono_fold() {
    const Stereo in = noise(1.5, 0.5f, 7u);
    for (std::uint32_t slope = 0; slope < 5; ++slope) {
        for (const auto& w : {std::pair<float, float>{0, 100}, {30, 170}, {100, 20}, {0, 0}, {60, 200}}) {
            auto p = make(cfg(120.0f, slope, w.first, w.second));
            const Stereo y = render(*p, in);
            double worst = 0.0;
            for (std::size_t i = 0; i < in.l.size(); ++i)
                worst = std::max(worst, std::fabs(static_cast<double>(y.l[i]) + y.r[i] - in.l[i] - in.r[i]));
            CHECK(worst <= 1e-6, "slope %u widths %g/%g: fold error %g", slope, w.first, w.second, worst);
        }
    }
}

// 2: 100 % / 100 % and bypass copy the input bit for bit.
void test_transparent() {
    const Stereo in = noise(1.0, 0.8f, 11u);
    for (std::uint32_t slope = 0; slope < 5; ++slope) {
        auto p = make(cfg(250.0f, slope, 100.0f, 100.0f));
        const Stereo y = render(*p, in);
        CHECK(std::memcmp(y.l.data(), in.l.data(), in.l.size() * sizeof(float)) == 0 &&
                  std::memcmp(y.r.data(), in.r.data(), in.r.size() * sizeof(float)) == 0,
              "100/100 slope %u not bit-exact", slope);
        Settings by = cfg(250.0f, slope, 0.0f, 100.0f);
        by.push_back({bm::kBypass, 1.0f});
        auto q = make(by);
        const Stereo z = render(*q, in);
        CHECK(std::memcmp(z.l.data(), in.l.data(), in.l.size() * sizeof(float)) == 0 &&
                  std::memcmp(z.r.data(), in.r.data(), in.r.size() * sizeof(float)) == 0,
              "bypass slope %u not bit-exact", slope);
    }
    auto p = make({});
    CHECK(p->latency() == 0, "latency %u", p->latency());
}

// 3: equal widths scale the side's magnitude at every frequency (the legs
// sum to an all-pass; the 6 dB/oct pair sums to exactly 1, so no phase).
void test_equal_widths() {
    const Stereo in = noise(1.0, 0.5f, 3u);
    auto p = make(cfg(90.0f, 0, 50.0f, 50.0f));
    const Stereo y = render(*p, in);
    double worst = 0.0;
    for (std::size_t i = 0; i < in.l.size(); ++i) {
        const double m = 0.5 * (static_cast<double>(in.l[i]) + in.r[i]);
        const double s = 0.5 * (static_cast<double>(in.l[i]) - in.r[i]);
        worst = std::max(worst, std::fabs(y.l[i] - (m + 0.5 * s)));
        worst = std::max(worst, std::fabs(y.r[i] - (m - 0.5 * s)));
    }
    CHECK(worst <= 2e-7, "6 dB/oct: |S' - 0.5 S| %g", worst);
    for (std::uint32_t slope = 1; slope < 5; ++slope) {
        for (double t : {0.25, 1.0, 4.0}) {
            const Stereo tone = side_tone(90.0 * t, 0.25f, 1.2);
            auto q = make(cfg(90.0f, slope, 50.0f, 50.0f));
            const Stereo z = render(*q, tone);
            const double got = db(side_rms(z, kSettle) / side_rms(tone, kSettle));
            CHECK(std::fabs(got - db(0.5)) <= 0.1, "slope %u at %gx: %.2f dB, want -6.02", slope, t, got);
        }
    }
}

// 4: the side gain at f0/4, f0 and 4 f0 against the analytic curve, +-0.5 dB.
void test_transition() {
    const double f0 = 100.0;
    for (std::uint32_t slope = 0; slope < 5; ++slope) {
        for (const auto& w : {std::pair<double, double>{0.0, 1.0}, {0.5, 1.0}, {0.25, 1.5}, {1.0, 0.3}}) {
            for (double t : {0.25, 1.0, 4.0}) {
                const Stereo in = side_tone(f0 * t, 0.25f, 1.2);
                auto p = make(cfg(static_cast<float>(f0), slope, static_cast<float>(100 * w.first),
                                  static_cast<float>(100 * w.second)));
                const Stereo y = render(*p, in);
                const std::size_t half = kSettle;
                const double got = db(side_rms(y, half) / side_rms(in, half));
                const double want = db(analytic(slope, w.first, w.second, t));
                CHECK(std::fabs(got - want) <= 0.5, "slope %u widths %g/%g at %gx: %.2f dB, want %.2f", slope, w.first,
                      w.second, t, got, want);
            }
        }
    }
}

// 4b: between the two widths and monotonic from one to the other.
void test_monotonic() {
    const double f0 = 100.0;
    const double tol_db = 0.15;
    for (std::uint32_t slope = 0; slope < 4; ++slope) {
        for (const auto& w : {std::pair<double, double>{0.0, 1.0}, {0.5, 1.0}, {1.0, 0.3}}) {
            double prev = 0.0;
            bool first = true;
            const double lo = std::min(w.first, w.second), hi = std::max(w.first, w.second);
            const double dir = w.second > w.first ? 1.0 : -1.0;
            for (double t : {0.1, 0.2, 0.4, 0.7, 1.0, 1.5, 2.5, 5.0, 10.0}) {
                const Stereo in = side_tone(f0 * t, 0.25f, 1.2);
                auto p = make(cfg(static_cast<float>(f0), slope, static_cast<float>(100 * w.first),
                                  static_cast<float>(100 * w.second)));
                const Stereo y = render(*p, in);
                const std::size_t half = kSettle;
                const double g = side_rms(y, half) / side_rms(in, half);
                if (lo > 0.0) CHECK(db(g / lo) >= -tol_db && db(g / hi) <= tol_db, "slope %u %g/%g at %gx: gain %g outside [%g, %g]",
                                    slope, w.first, w.second, t, g, lo, hi);
                if (!first) CHECK(dir * db(g / prev) >= -tol_db, "slope %u %g/%g not monotonic at %gx", slope, w.first, w.second, t);
                prev = g;
                first = false;
            }
        }
    }
}

// 4c: regression (ADR-0382 amendment): with the widths close the side must stay
// between them. The old 5 % blend mixed the dry side with the legs' all-pass
// sum and notched at the corner (wL 97.5 %, wH 100 %, 24 dB/oct: ~0.6 %).
void test_close_widths_no_notch() {
    const double f0 = 100.0;
    for (std::uint32_t slope = 0; slope < 5; ++slope) {
        for (double wl : {90.0, 92.5, 95.0, 96.5, 97.5, 99.0, 99.9}) {
            for (double t : {0.25, 0.7, 1.0, 1.4, 4.0}) {
                const Stereo in = side_tone(f0 * t, 0.25f, 1.2);
                auto p = make(cfg(static_cast<float>(f0), slope, static_cast<float>(wl), 100.0f));
                const Stereo y = render(*p, in);
                const double g = side_rms(y, kSettle) / side_rms(in, kSettle);
                CHECK(db(g / (wl / 100.0)) >= -0.5 && db(g) <= 0.5, "slope %u wL %g at %gx: gain %g outside [%g, 1]",
                      slope, wl, t, g, wl / 100.0);
            }
        }
    }
}

// 5: the defaults fold the low side to the centre and leave 1 kHz alone.
// A second-order leg is -20.0 dB at a third of the corner, so the 30 Hz bar
// has the tolerance of the measurement.
void test_defaults() {
    const auto gain = [](double f) {
        const Stereo in = side_tone(f, 0.25f, 1.2);
        auto p = make({});
        const Stereo y = render(*p, in);
        const std::size_t half = kSettle;
        return db(side_rms(y, half) / side_rms(in, half));
    };
    CHECK(gain(30.0) <= -19.9, "30 Hz: %.2f dB", gain(30.0));
    CHECK(gain(20.0) <= -26.0, "20 Hz: %.2f dB", gain(20.0));
    CHECK(std::fabs(gain(1000.0)) <= 0.1, "1 kHz: %.3f dB", gain(1000.0));
    auto p = make({});
    CHECK(p->param(bm::kFreq) == 90.0f && p->param(bm::kSlope) == 1.0f && p->param(bm::kWidthLow) == 0.0f &&
              p->param(bm::kWidthHigh) == 100.0f,
          "default parameters");
}

// 6: a frequency sweep and slope switches mid-block: finite, no denormals,
// no step. The third difference of a 100 Hz tone is ~1e-6; a click of -60
// dBFS is 1e-3.
void test_automation() {
    const Stereo in = side_tone(100.0, 0.25f, 3.0);
    std::vector<Ev> ev;
    const std::uint64_t frames = in.l.size();
    for (std::uint64_t f = 0; f < frames; f += 128) {
        const double n = static_cast<double>(f) / static_cast<double>(frames);
        ev.push_back({f, bm::kFreq, static_cast<float>(20.0 * std::pow(25.0, n < 0.5 ? 2.0 * n : 2.0 - 2.0 * n))});
    }
    // Switches 100-300 samples apart (inside one fade) and at the 20 Hz end.
    const std::uint64_t at[] = {10001, 30030, 30130, 30330, 52009, 52100, 70777, 99999, 100100, 120005, 120200};
    std::uint32_t k = 0;
    for (std::uint64_t f : at) ev.push_back({f, bm::kSlope, static_cast<float>(k++ % 5)});
    std::sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.frame < b.frame; });
    auto p = make(cfg(20.0f, 1, 0.0f, 100.0f));
    const Stereo y = render(*p, in, ev);
    double worst = 0.0;
    long bad = 0;
    for (const auto* ch : {&y.l, &y.r}) {
        for (std::size_t i = 3; i < ch->size(); ++i) {
            const float v = (*ch)[i];
            if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) ++bad;
            const double d3 = static_cast<double>(v) - 3.0 * (*ch)[i - 1] + 3.0 * (*ch)[i - 2] - (*ch)[i - 3];
            worst = std::max(worst, std::fabs(d3));
        }
    }
    CHECK(bad == 0, "%ld non-finite or denormal samples", bad);
    CHECK(worst <= 1e-3, "click: third difference %g (-60 dBFS is 1e-3)", worst);
}

// 6b: a slope switch on a running low side tone must not leak it. A
// crossfade of the old and the new crossover's settled outputs stays, sample
// by sample, between the two (a convex combination); a new crossover that
// starts from zero state on a running 40 Hz tone adds a transient of its own
// outside that band (at 20 Hz a first-order pole has tau 8 ms, longer than
// the 10 ms fade). The band is checked over the 100 ms after the switch,
// with 1e-3 (-60 dBFS) of room, and the output ends at the new slope's side.
double side_at(const Stereo& s, std::size_t i) { return 0.5 * (static_cast<double>(s.l[i]) - s.r[i]); }

void test_slope_switch_leak() {
    const std::size_t at = 24000, span = 4800;  // 100 ms
    const Stereo in = side_tone(40.0, 0.25f, 1.5);
    for (float f : {20.0f, 40.0f, 60.0f}) {
        Stereo steady[5];
        for (std::uint32_t s = 0; s < 5; ++s) {
            auto p = make(cfg(f, s, 0.0f, 100.0f));
            steady[s] = render(*p, in);
        }
        for (std::uint32_t from = 0; from < 5; ++from) {
            for (std::uint32_t to = 0; to < 5; ++to) {
                if (from == to) continue;
                auto p = make(cfg(f, from, 0.0f, 100.0f));
                const Stereo y = render(*p, in, {{at, bm::kSlope, static_cast<float>(to)}});
                double over = 0.0;
                for (std::size_t i = at; i < at + span; ++i) {
                    const double o = side_at(steady[from], i), n = side_at(steady[to], i), v = side_at(y, i);
                    over = std::max({over, v - std::max(o, n), std::min(o, n) - v});
                }
                CHECK(over <= 1e-3, "%g Hz, slope %u -> %u: %g outside the old/new band", static_cast<double>(f), from, to, over);
                double tail = 0.0;
                for (std::size_t i = in.l.size() - 4800; i < in.l.size(); ++i)
                    tail = std::max(tail, std::fabs(side_at(y, i) - side_at(steady[to], i)));
                CHECK(tail <= 1e-3, "%g Hz, %u -> %u: ends %g from the new slope's side", static_cast<double>(f), from, to, tail);
            }
        }
    }
}

// 6c: a second slope switch less than 10 ms after the first (inside its
// fade) must not drop the weight the old crossover still carried.
void test_double_switch_no_step() {
    const Stereo in = side_tone(100.0, 0.25f, 2.0);
    const std::uint32_t pairs[][3] = {{0, 3, 2}, {3, 0, 1}, {1, 2, 0}, {2, 1, 3}, {4, 1, 0}, {2, 4, 3}};
    for (const auto& q : pairs) {
        for (std::uint64_t gap : {40u, 240u, 400u}) {
            auto p = make(cfg(90.0f, q[0], 30.0f, 100.0f));
            const std::uint64_t t0 = 30000;
            // Several requests inside one fade: each is a step in the stream
            // of settings, none may be a step in the audio.
            const Stereo y = render(*p, in, {{t0, bm::kSlope, static_cast<float>(q[1])},
                                              {t0 + gap, bm::kSlope, static_cast<float>(q[2])},
                                              {t0 + gap + 60, bm::kSlope, static_cast<float>(q[0])},
                                              {t0 + 2 * gap + 60, bm::kSlope, static_cast<float>(q[2])}});
            double worst = 0.0;
            for (const auto* ch : {&y.l, &y.r})
                for (std::size_t i = 3; i < ch->size(); ++i) {
                    const double d3 = static_cast<double>((*ch)[i]) - 3.0 * (*ch)[i - 1] + 3.0 * (*ch)[i - 2] - (*ch)[i - 3];
                    worst = std::max(worst, std::fabs(d3));
                }
            CHECK(worst <= 1e-3, "slopes %u %u %u gap %llu: third difference %g", q[0], q[1], q[2],
                  static_cast<unsigned long long>(gap), worst);
            // The last request wins.
            auto ref = make(cfg(90.0f, q[2], 30.0f, 100.0f));
            const Stereo z = render(*ref, in);
            const std::size_t from = in.l.size() - 9600;
            CHECK(std::fabs(side_rms(y, from) - side_rms(z, from)) <= 0.01 * side_rms(z, from),
                  "slopes %u %u %u: ends at %g, want %g", q[0], q[1], q[2], side_rms(y, from), side_rms(z, from));
        }
    }
}

// 7: no heap call in process(), with automation and slope switches.
void test_no_allocation() {
    const Stereo in = noise(0.5, 0.5f, 5u);
    std::vector<Ev> ev = {{1000, bm::kFreq, 300.0f}, {3000, bm::kSlope, 3.0f}, {7000, bm::kSlope, 0.0f},
                          {9000, bm::kWidthLow, 40.0f}, {12000, bm::kBypass, 1.0f}, {15000, bm::kBypass, 0.0f}};
    auto p = make({});
    long allocations = 0;
    render(*p, in, ev, 100, &allocations);
    CHECK(allocations == 0, "%ld heap calls in process()", allocations);
}

// 8: the mid is never touched: a centred input comes out unchanged.
void test_mid_untouched() {
    Stereo in = noise(1.0, 0.5f, 9u);
    in.r = in.l;
    for (std::uint32_t slope = 0; slope < 5; ++slope) {
        auto p = make(cfg(200.0f, slope, 0.0f, 200.0f));
        const Stereo y = render(*p, in);
        double worst = 0.0;
        for (std::size_t i = 0; i < in.l.size(); ++i)
            worst = std::max({worst, std::fabs(static_cast<double>(y.l[i]) - in.l[i]), std::fabs(static_cast<double>(y.r[i]) - in.r[i])});
        CHECK(worst <= 1e-7, "slope %u: mid moved by %g", slope, worst);
    }
}

}  // namespace

int main() {
    test_mono_fold();
    test_transparent();
    test_equal_widths();
    test_transition();
    test_monotonic();
    test_close_widths_no_notch();
    test_defaults();
    test_automation();
    test_slope_switch_leak();
    test_double_switch_no_step();
    test_no_allocation();
    test_mid_untouched();
    if (g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("dsp_bass_mono: all checks passed\n");
    return 0;
}
