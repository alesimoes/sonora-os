// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS Spring does to a sound (ADR-0412 section 4).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/native/spring.h"

namespace {
long g_heap_calls = 0;
}
void* operator new(std::size_t n) {
    ++g_heap_calls;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora::native;
using namespace sonora::native::spring;
namespace dsp = sonora::dsp;

int failed = 0;

#define CHECK(cond, ...)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                              \
            std::fprintf(stderr, "\n");                                         \
            ++failed;                                                           \
        }                                                                       \
    } while (0)

constexpr double kFs = 48000.0;
using Signal = std::vector<float>;
struct Stereo {
    Signal l, r;
};
struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;

Signal white(std::size_t n) {
    Signal x(n);
    std::uint32_t s = 0x1234567u;
    for (float& v : x) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        v = 0.1f * (static_cast<float>(s) / 2147483648.0f - 1.0f);
    }
    return x;
}

Signal impulse(std::size_t n) {
    Signal x(n, 0.0f);
    x[0] = 0.1f;  // under the limiter's threshold
    return x;
}

Stereo render(const Settings& settings, const Stereo& in, std::uint32_t block = 128) {
    auto p = make_spring();
    for (const Setting& s : settings) p->set_param(s.index, s.value);
    CHECK(p->prepare(kFs, block, 2), "prepare");
    Stereo out{Signal(in.l.size()), Signal(in.l.size())};
    const long before = g_heap_calls;
    for (std::size_t pos = 0; pos < in.l.size(); pos += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.l.size() - pos));
        const float* i[2] = {in.l.data() + pos, in.r.data() + pos};
        float* o[2] = {out.l.data() + pos, out.r.data() + pos};
        AudioBuffers io{};
        io.in = i;
        io.out = o;
        io.channels = 2;
        io.frames = n;
        p->process(io, nullptr, 0, Transport{});
    }
    CHECK(g_heap_calls == before, "%ld heap calls in process()", g_heap_calls - before);
    return out;
}

Settings wet(Settings extra = {}) {
    Settings s = {{kMix, 100.0f}, {kLowCut, 20.0f}};
    s.insert(s.end(), extra.begin(), extra.end());
    return s;
}

std::size_t first_sound(const Signal& x) {
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::fabs(x[i]) > 1e-6f) return i;
    return x.size();
}

Signal band(const Signal& x, double hz, double q) {
    const dsp::BiquadCoeffs c = dsp::design_matched({dsp::Shape::BandPass, hz, q, 0.0}, kFs);
    dsp::BiquadState a, b;
    Signal y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) y[i] = static_cast<float>(b.tick(c, a.tick(c, x[i])));
    return y;
}

double energy(const Signal& x, std::size_t from, std::size_t to) {
    double e = 0.0;
    for (std::size_t i = from; i < to && i < x.size(); ++i) e += static_cast<double>(x[i]) * x[i];
    return e;
}

// Schroeder backward integration, the slope from -5 to -25 dB.
double t60(const Signal& x) {
    std::vector<double> tail(x.size() + 1, 0.0);
    for (std::size_t i = x.size(); i-- > 0;) tail[i] = tail[i + 1] + static_cast<double>(x[i]) * x[i];
    std::size_t a = 0, b = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double db = 10.0 * std::log10(tail[i] / tail[0] + 1e-30);
        if (a == 0 && db <= -5.0) a = i;
        if (db <= -25.0) {
            b = i;
            break;
        }
    }
    return 3.0 * static_cast<double>(b - a) / kFs;
}

void onset_and_predelay() {
    const Signal x = impulse(24000);
    const std::size_t at0 = first_sound(render(wet(), {x, x}).l);
    const std::size_t at20 = first_sound(render(wet({{kPredelay, 20.0f}}), {x, x}).l);
    // Nothing comes out before the spring's own travel: under 37 ms.
    CHECK(at0 > 1000 && at0 < 1900, "onset %zu samples", at0);
    CHECK(at20 == at0 + 960, "pre-delay moved the onset by %zd", static_cast<std::ptrdiff_t>(at20 - at0));
    CHECK(make_spring()->latency() == 0, "latency");
}

void decay_follows_the_control() {
    const Signal x = impulse(static_cast<std::size_t>(5.0 * kFs));
    for (float tank : {0.0f, 1.0f}) {
        for (float seconds : {1.5f, 3.0f}) {
            const double got = t60(band(render(wet({{kTank, tank}, {kDecay, seconds}}), {x, x}).l, 1000.0, 1.4));
            CHECK(std::fabs(got - seconds) < 0.2 * seconds, "tank %.0f, set %.1f s, got %.2f s", tank, seconds, got);
        }
    }
}

// The high end of the first echo arrives after the low end.
void it_chirps() {
    const Signal y = render(wet(), {impulse(4096), impulse(4096)}).l;
    const auto centre = [&](double hz) {
        const Signal b = band(y, hz, 2.0);
        double m = 0.0, e = 0.0;
        for (std::size_t i = 0; i < 2900; ++i) {
            const double p = static_cast<double>(b[i]) * b[i];
            m += p * static_cast<double>(i);
            e += p;
        }
        return m / (e + 1e-30);
    };
    const double low = centre(500.0), high = centre(3500.0);
    CHECK(high > low + 0.0015 * kFs, "500 Hz at %.0f, 3.5 kHz at %.0f samples", low, high);
}

void mono_fold() {
    const Signal x = white(static_cast<std::size_t>(3.0 * kFs));
    const std::size_t n = x.size(), from = n / 3;
    const Stereo s = render(wet(), {x, x});
    Signal fold(n);
    double lr = 0.0;
    for (std::size_t i = 0; i < n; ++i) fold[i] = 0.5f * (s.l[i] + s.r[i]);
    for (std::size_t i = from; i < n; ++i) lr += static_cast<double>(s.l[i]) * s.r[i];
    const double l = energy(s.l, from, n), r = energy(s.r, from, n);
    const double correlation = lr / std::sqrt(l * r);
    const double drop = 10.0 * std::log10(0.5 * (l + r) / energy(fold, from, n));
    CHECK(correlation > -0.2 && correlation < 0.5, "correlation %.2f", correlation);
    CHECK(drop < 4.5, "mono fold %.1f dB down", drop);
    // One pickup: the amp tank is the same on both sides.
    const Stereo amp = render(wet({{kTank, 1.0f}}), {x, x});
    CHECK(amp.l == amp.r, "amp tank differs between sides");
}

void low_cut_holds_the_bass_out() {
    Signal x(static_cast<std::size_t>(2.0 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = 0.1f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 80.0 * i / kFs));
    const Stereo open = render(wet(), {x, x});
    const Stereo cut = render(wet({{kLowCut, 600.0f}}), {x, x});
    const double db = 10.0 * std::log10(energy(cut.l, x.size() / 2, x.size()) / energy(open.l, x.size() / 2, x.size()));
    CHECK(db < -20.0, "80 Hz only %.1f dB down", db);
}

void dry_and_blocks() {
    const Signal l = white(12000);
    Signal r = l;
    for (float& v : r) v *= -0.5f;
    const Stereo dry = render({{kMix, 0.0f}}, {l, r});
    CHECK(dry.l == l && dry.r == r, "mix 0 is not the input");
    const Stereo a = render(wet({{kPredelay, 30.0f}}), {l, r}, 512);
    const Stereo b = render(wet({{kPredelay, 30.0f}}), {l, r}, 37);
    CHECK(a.l == b.l && a.r == b.r, "the output depends on the block size");
}

}  // namespace

int main() {
    onset_and_predelay();
    decay_follows_the_control();
    it_chirps();
    mono_fold();
    low_cut_holds_the_bass_out();
    dry_and_blocks();
    if (failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failed);
        return 1;
    }
    std::printf("test_dsp_spring: all passed\n");
    return 0;
}
