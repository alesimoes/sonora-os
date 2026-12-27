// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <new>

#include "sonora/dsp/fft.h"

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

namespace rs_test {

using namespace sonora::native;

int g_failed = 0;

Signal white(std::size_t n, std::uint32_t seed) {
    std::uint32_t x = seed * 2654435761u + 1u;
    Signal v(n);
    for (double& s : v) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s = static_cast<double>(x) / 2147483648.0 - 1.0;
    }
    return v;
}

Signal tone(std::size_t n, double hz, double amplitude) {
    Signal v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = amplitude * std::sin(2.0 * kPi * hz * static_cast<double>(i) / kFs);
    return v;
}

Signal mix(const Signal& a, double ga, const Signal& b, double gb) {
    Signal v(a.size());
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = ga * a[i] + gb * b[i];
    return v;
}

Stereo stereo(const Signal& l, const Signal& r) {
    Stereo s;
    for (double v : l) s.l.push_back(static_cast<float>(v));
    for (double v : r) s.r.push_back(static_cast<float>(v));
    return s;
}

Stereo both(const Signal& x) { return stereo(x, x); }

std::unique_ptr<Processor> make(const Settings& s, double fs, std::uint32_t channels) {
    auto p = make_resonance();
    for (const Setting& x : s) p->set_param(x.index, x.value);
    CHECK(p->prepare(fs, 512, channels));
    return p;
}

Stereo render(Processor& p, const Stereo& in, std::uint32_t block, long* allocations) {
    const bool two = !in.r.empty();
    const std::size_t latency = p.latency(), n = in.l.size() + latency;
    Stereo x = in, y;
    x.l.resize(n, 0.0f);
    y.l.assign(n, 0.0f);
    if (two) {
        x.r.resize(n, 0.0f);
        y.r.assign(n, 0.0f);
    }
    for (std::size_t pos = 0; pos < n; pos += block) {
        const auto m = static_cast<std::uint32_t>(std::min<std::size_t>(block, n - pos));
        const float* i[2] = {x.l.data() + pos, two ? x.r.data() + pos : nullptr};
        float* o[2] = {y.l.data() + pos, two ? y.r.data() + pos : nullptr};
        const long before = g_allocations.load();
        t_counting = true;
        p.process(AudioBuffers{i, o, nullptr, two ? 2u : 1u, 0, m}, nullptr, 0, Transport{});
        t_counting = false;
        if (allocations != nullptr) *allocations += g_allocations.load() - before;
    }
    const auto cut = static_cast<std::ptrdiff_t>(latency);
    y.l.erase(y.l.begin(), y.l.begin() + cut);
    if (two) y.r.erase(y.r.begin(), y.r.begin() + cut);
    return y;
}

Stereo run(const Settings& s, const Stereo& in) {
    auto p = make(s, kFs, in.r.empty() ? 1 : 2);
    return render(*p, in);
}

double level_db(const std::vector<float>& x, double lo_hz, double hi_hz, std::size_t from, std::size_t length) {
    const std::size_t have = length != 0 ? length : x.size() - from;
    std::uint32_t n = 256;
    while (2 * static_cast<std::size_t>(n) <= have) n *= 2;
    sonora::dsp::Fft fft;
    CHECK(fft.prepare(n));
    std::vector<std::complex<double>> z(n);
    for (std::uint32_t i = 0; i < n; ++i) z[i] = x[from + i] * (0.5 - 0.5 * std::cos(2.0 * kPi * i / n));
    fft.forward(z.data());
    double sum = 0.0;
    for (std::uint32_t k = 1; k < n / 2; ++k) {
        const double f = k * kFs / n;
        if (f >= lo_hz && f < hi_hz) sum += std::norm(z[k]);
    }
    return 10.0 * std::log10(sum + 1e-30);
}

double worst_difference(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size()) return 1e9;
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
    return worst;
}

}  // namespace rs_test

int main() {
    rs_test::processor_tests();
    rs_test::stereo_tests();
    if (rs_test::g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", rs_test::g_failed);
        return 1;
    }
    std::printf("dsp_resonance: all checks passed\n");
    return 0;
}
