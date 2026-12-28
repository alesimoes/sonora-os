// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Rotary (ADR-0414 section 6): the dry path, the mono fold, the rotors'
// speeds and their Doppler heard in the output, acceleration and brake, the
// same output at any block size, and no heap call in process(). Stand-alone
// (the SDK and the plugin only), so it runs in the Portable and RTSan jobs.
//
//   test_dsp_rotary
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

#include "sonora/native/processor_base.h"
#include "sonora/native/rotary.h"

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
namespace rt = sonora::native::rotary;

int g_failed = 0;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;

struct Stereo {
    std::vector<float> l, r;
};
struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;

std::unique_ptr<Processor> make(const Settings& s, std::uint32_t channels = 2) {
    auto p = make_rotary();
    for (const Setting& x : s) p->set_param(x.index, x.value);
    CHECK(p->prepare(kFs, 512, channels), "prepare");
    return p;
}

Stereo tone(double hz, double seconds) {
    Stereo s;
    const auto n = static_cast<std::size_t>(seconds * kFs);
    s.l.resize(n);
    for (std::size_t i = 0; i < n; ++i) s.l[i] = static_cast<float>(0.25 * std::sin(2.0 * kPi * hz * i / kFs));
    s.r = s.l;
    return s;
}

// Counts heap calls inside process() only.
Stereo render(Processor& p, const Stereo& in, std::uint32_t block = 100, std::uint32_t channels = 2) {
    Stereo out = in;
    const auto n = static_cast<std::uint32_t>(in.l.size());
    for (std::uint32_t at = 0; at < n; at += block) {
        const std::uint32_t m = std::min(block, n - at);
        const float* ins[2] = {in.l.data() + at, in.r.data() + at};
        float* outs[2] = {out.l.data() + at, out.r.data() + at};
        t_counting = true;
        p.process(AudioBuffers{ins, outs, nullptr, channels, 0, m}, nullptr, 0, Transport{});
        t_counting = false;
    }
    return out;
}

double worst_difference(const std::vector<float>& a, const std::vector<float>& b) {
    double w = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) w = std::max(w, std::fabs(static_cast<double>(a[i]) - b[i]));
    return w;
}

void test_dry_is_exact() {
    Stereo in = tone(440.0, 0.5);
    for (float& v : in.r) v *= -0.5f;
    auto p = make({{rt::kMix, 0.0f}});
    const Stereo y = render(*p, in);
    CHECK(worst_difference(y.l, in.l) == 0.0 && worst_difference(y.r, in.r) == 0.0, "mix 0 changes the signal");
    CHECK(p->latency() == 0, "latency %u", p->latency());
}

// Latency 0 is what the path does: with the rotors stopped where they start,
// the horn facing the front microphone, a click is loudest on its own sample.
void test_path_adds_no_delay() {
    for (const double fs : {44100.0, 48000.0, 96000.0}) {
        auto p = make_rotary();
        p->set_param(rt::kSpeed, 2.0f);
        p->set_param(rt::kWidth, 0.0f);
        CHECK(p->prepare(fs, 512, 2), "prepare");
        Stereo in;
        in.l.assign(512, 0.0f);
        in.l[100] = 0.5f;
        in.r = in.l;
        const Stereo y = render(*p, in);
        std::size_t top = 0;
        for (std::size_t i = 0; i < y.l.size(); ++i)
            if (std::fabs(y.l[i]) > std::fabs(y.l[top])) top = i;
        CHECK(top == 100 + p->latency(), "%.0f Hz: loudest %d samples late, latency %u", fs,
              static_cast<int>(top) - 100, p->latency());
    }
}

// (L + R) / 2 at full width is the front microphone, which is width 0.
void test_mono_fold() {
    for (double hz : {100.0, 476.0, 800.0, 3000.0}) {
        auto wide = make({{rt::kSpeed, 1.0f}, {rt::kWidth, 100.0f}});
        auto narrow = make({{rt::kSpeed, 1.0f}, {rt::kWidth, 0.0f}});
        const Stereo in = tone(hz, 1.0);
        const Stereo a = render(*wide, in), b = render(*narrow, in);
        std::vector<float> fold(a.l.size());
        for (std::size_t i = 0; i < fold.size(); ++i) fold[i] = 0.5f * (a.l[i] + a.r[i]);
        CHECK(worst_difference(fold, b.l) < 1e-6, "%.0f Hz fold differs by %g", hz, worst_difference(fold, b.l));
        CHECK(worst_difference(b.l, b.r) == 0.0, "width 0 is not mono");
        CHECK(worst_difference(a.l, a.r) > 0.01, "%.0f Hz: width 100 is mono", hz);
        // A mono instance is the same microphone.
        auto mono = make({{rt::kSpeed, 1.0f}}, 1);
        const Stereo m = render(*mono, in, 100, 1);
        CHECK(worst_difference(m.l, b.l) < 1e-6, "%.0f Hz mono instance differs", hz);
    }
}

// The level's strongest periodicity between 0.3 and 10 Hz, over `seconds`.
double level_rate(const std::vector<float>& y, double from_s, double seconds) {
    const std::size_t hop = 240, from = static_cast<std::size_t>(from_s * kFs);
    std::vector<double> env;
    for (std::size_t at = from; at + hop <= y.size() && env.size() * hop < seconds * kFs; at += hop) {
        double e = 0.0;
        for (std::size_t i = at; i < at + hop; ++i) e += static_cast<double>(y[i]) * y[i];
        env.push_back(std::sqrt(e / hop));
    }
    double mean = 0.0;
    for (double v : env) mean += v;
    mean /= env.size();
    double best = 0.0, at_hz = 0.0;
    for (double hz = 0.3; hz <= 10.0; hz += 0.005) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < env.size(); ++i) {
            const double w = 2.0 * kPi * hz * i * hop / kFs;
            re += (env[i] - mean) * std::cos(w);
            im += (env[i] - mean) * std::sin(w);
        }
        if (re * re + im * im > best) {
            best = re * re + im * im;
            at_hz = hz;
        }
    }
    return at_hz;
}

void test_speeds() {
    struct Case {
        float speed;
        double tone_hz, rpm;
    };
    for (const Case c : {Case{0, 4000.0, 48.0}, Case{1, 4000.0, 400.0}, Case{0, 200.0, 40.0}, Case{1, 200.0, 340.0}}) {
        auto p = make({{rt::kSpeed, c.speed}, {rt::kWidth, 0.0f}});
        const Stereo y = render(*p, tone(c.tone_hz, 9.0));
        const double got = level_rate(y.l, 0.5, 8.0) * 60.0;
        CHECK(std::fabs(got - c.rpm) < 0.05 * c.rpm, "%.0f Hz speed %.0f: %.1f rpm, want %.0f", c.tone_hz,
              c.speed, got, c.rpm);
    }
}

// The fast horn moves a 3 kHz tone by +-2 pi f_rot r / c = +-2.2 %.
void test_doppler() {
    auto p = make({{rt::kSpeed, 1.0f}, {rt::kWidth, 0.0f}});
    const Stereo y = render(*p, tone(3000.0, 1.5));
    std::vector<double> ups;
    for (std::size_t i = 4800; i < y.l.size(); ++i) {
        if (y.l[i - 1] < 0.0f && y.l[i] >= 0.0f) {
            ups.push_back(static_cast<double>(i - 1) + static_cast<double>(y.l[i - 1]) / (y.l[i - 1] - y.l[i]));
        }
    }
    double lo = 1e9, hi = 0.0;
    for (std::size_t i = 30; i < ups.size(); i += 5) {
        const double f = 30.0 * kFs / (ups[i] - ups[i - 30]);
        lo = std::min(lo, f);
        hi = std::max(hi, f);
    }
    const double want = 3000.0 * 2.0 * kPi * (400.0 / 60.0) * 0.18 / 343.0;  // 66 Hz
    CHECK(std::fabs(0.5 * (hi - lo) - want) < 0.15 * want, "deviation %.1f Hz, want %.1f", 0.5 * (hi - lo), want);
    CHECK(std::fabs(0.5 * (hi + lo) - 3000.0) < 10.0, "centre %.1f Hz", 0.5 * (hi + lo));
}

struct Rpm {
    double horn, drum;
};
Rpm rpm(Processor& p) {
    static sonora::plugin::TelemetrySnapshot s;
    CHECK(dynamic_cast<ProcessorBase&>(p).telemetry().block().read(s), "no telemetry");
    return {s.meters[rt::kMeterHornRpm], s.meters[rt::kMeterDrumRpm]};
}

// Renders `seconds` after sending `speed` as an automation event.
void switch_and_run(Processor& p, float speed, double seconds) {
    const Stereo in = tone(1000.0, seconds);
    Stereo out = in;
    const auto n = static_cast<std::uint32_t>(in.l.size());
    const ParamEvent e{0, rt::kSpeed, speed};
    for (std::uint32_t at = 0; at < n; at += 256) {
        const float* ins[2] = {in.l.data() + at, in.r.data() + at};
        float* outs[2] = {out.l.data() + at, out.r.data() + at};
        p.process(AudioBuffers{ins, outs, nullptr, 2, 0, std::min(256u, n - at)}, &e, at == 0 ? 1u : 0u,
                  Transport{});
    }
}

void test_acceleration() {
    auto p = make({{rt::kSpeed, 0.0f}});
    switch_and_run(*p, 0.0f, 0.1);
    CHECK(std::fabs(rpm(*p).horn - 48.0) < 0.1 && std::fabs(rpm(*p).drum - 40.0) < 0.1, "slow");
    switch_and_run(*p, 1.0f, 0.35);  // one horn time constant
    const Rpm early = rpm(*p);
    CHECK(early.horn > 240.0 && early.horn < 310.0, "horn after 0.35 s: %.0f rpm", early.horn);
    CHECK(early.drum > 60.0 && early.drum < 130.0, "drum after 0.35 s: %.0f rpm", early.drum);
    switch_and_run(*p, 1.0f, 2.65);
    CHECK(rpm(*p).horn > 398.0 && rpm(*p).drum < 320.0, "after 3 s: %.0f, %.0f", rpm(*p).horn, rpm(*p).drum);
    switch_and_run(*p, 2.0f, 30.0);
    CHECK(rpm(*p).horn == 0.0 && rpm(*p).drum < 1.0, "brake: %.2f, %.2f", rpm(*p).horn, rpm(*p).drum);
    // Ramp 400 %: four times slower.
    auto slow = make({{rt::kSpeed, 0.0f}, {rt::kRamp, 400.0f}});
    switch_and_run(*slow, 1.0f, 1.4);
    CHECK(rpm(*slow).horn > 240.0 && rpm(*slow).horn < 310.0, "ramp 400 %%: %.0f rpm", rpm(*slow).horn);
}

double rms(const std::vector<float>& y, std::size_t from) {
    double e = 0.0;
    for (std::size_t i = from; i < y.size(); ++i) e += static_cast<double>(y[i]) * y[i];
    return std::sqrt(e / static_cast<double>(y.size() - from));
}

// Output is dB after everything; Mix blends linearly with the dry input.
void test_output_and_mix() {
    const Stereo in = tone(900.0, 0.5);
    auto unity = make({});
    auto quiet = make({{rt::kOutput, -12.0f}});
    auto half = make({{rt::kMix, 50.0f}});
    const Stereo a = render(*unity, in), b = render(*quiet, in), c = render(*half, in);
    double out = 0.0, mix = 0.0;
    for (std::size_t i = 0; i < in.l.size(); ++i) {
        out = std::max(out, std::fabs(b.l[i] - a.l[i] * std::pow(10.0, -0.6)));
        mix = std::max(mix, std::fabs(c.l[i] - 0.5 * (static_cast<double>(in.l[i]) + a.l[i])));
    }
    CHECK(out < 1e-6, "Output -12 dB is off by %g", out);
    CHECK(mix < 1e-6, "Mix 50 is off by %g", mix);
}

// Horn / drum is the ratio between the two, half to each.
void test_balance() {
    for (const float db : {-12.0f, 12.0f}) {
        for (const double hz : {100.0, 8000.0}) {
            auto flat = make({{rt::kWidth, 0.0f}});
            auto moved = make({{rt::kWidth, 0.0f}, {rt::kBalance, db}});
            const Stereo in = tone(hz, 1.0);
            const Stereo a = render(*flat, in), b = render(*moved, in);
            const double got = 20.0 * std::log10(rms(b.l, 4800) / rms(a.l, 4800));
            const double want = (hz > rt::kCrossoverHz ? 0.5 : -0.5) * db;
            CHECK(std::fabs(got - want) < 0.05, "balance %.0f at %.0f Hz: %.2f dB", db, hz, got);
        }
    }
}

// Farther microphones hear less level movement.
void test_distance() {
    const auto swing = [](float distance) {
        auto p = make({{rt::kWidth, 0.0f}, {rt::kDistance, distance}});
        const Stereo y = render(*p, tone(4000.0, 3.0));
        double lo = 1e9, hi = 0.0;
        for (std::size_t at = 4800; at + 480 <= y.l.size(); at += 480) {
            double e = 0.0;
            for (std::size_t i = at; i < at + 480; ++i) e += static_cast<double>(y.l[i]) * y.l[i];
            lo = std::min(lo, e);
            hi = std::max(hi, e);
        }
        return 10.0 * std::log10(hi / lo);
    };
    const double near = swing(0.0f), far = swing(100.0f);
    CHECK(near > far + 3.0, "level swing %.1f dB near, %.1f dB far", near, far);
}

void test_block_size_and_heap() {
    const Stereo in = tone(900.0, 1.0);
    auto a = make({{rt::kSpeed, 1.0f}});
    auto b = make({{rt::kSpeed, 1.0f}});
    const Stereo x = render(*a, in, 64), y = render(*b, in, 512);
    CHECK(worst_difference(x.l, y.l) < 1e-6 && worst_difference(x.r, y.r) < 1e-6, "block size changes the output");
    CHECK(g_allocations.load() == 0, "%ld heap calls in process()", g_allocations.load());
}

}  // namespace

int main() {
    test_dry_is_exact();
    test_path_adds_no_delay();
    test_mono_fold();
    test_speeds();
    test_doppler();
    test_acceleration();
    test_output_and_mix();
    test_balance();
    test_distance();
    test_block_size_and_heap();
    std::printf("%s\n", g_failed == 0 ? "ok" : "FAILED");
    return g_failed == 0 ? 0 : 1;
}
