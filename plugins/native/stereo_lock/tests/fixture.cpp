// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>

#include "sonora/dsp/crossover.h"
#include "sonora/native/stereo_lock.h"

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

namespace sl_test {

using namespace sonora::native;

int g_failed = 0;
const double kDefaultXovers[5] = {150.0, 400.0, 2000.0, 8000.0, 12000.0};

std::unique_ptr<Processor> make(const Settings& s, double fs, std::uint32_t channels) {
    auto p = make_stereo_lock();
    for (const Setting& x : s) p->set_param(x.index, x.value);
    CHECK(p->prepare(fs, 512, channels));
    return p;
}

Stereo render(Processor& p, const Stereo& in, const std::vector<Ev>& events, std::uint32_t block, long* allocations) {
    const bool stereo = !in.r.empty();
    Stereo out{std::vector<float>(in.size()), std::vector<float>(stereo ? in.size() : 0)};
    std::vector<ParamEvent> pe;
    for (std::size_t pos = 0; pos < in.size(); pos += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - pos));
        pe.clear();
        for (const Ev& e : events)
            if (e.frame >= pos && e.frame < pos + n)
                pe.push_back({static_cast<std::uint32_t>(e.frame - pos), e.index, e.value});
        const float* i[2] = {in.l.data() + pos, stereo ? in.r.data() + pos : nullptr};
        float* o[2] = {out.l.data() + pos, stereo ? out.r.data() + pos : nullptr};
        const long before = g_allocations.load();
        t_counting = true;
        p.process(AudioBuffers{i, o, nullptr, stereo ? 2u : 1u, 0, n}, pe.data(), static_cast<std::uint32_t>(pe.size()),
                  Transport{});
        t_counting = false;
        if (allocations != nullptr) *allocations += g_allocations.load() - before;
    }
    return out;
}

std::vector<double> white(std::size_t n, std::uint32_t seed) {
    std::uint32_t x = seed * 2654435761u + 1u;
    std::vector<double> v(n);
    for (auto& s : v) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s = static_cast<double>(x) / 2147483648.0 - 1.0;
    }
    return v;
}

std::vector<double> band_of(const std::vector<double>& x, double fs, std::uint32_t band, const double* xovers) {
    sonora::dsp::LrBank bank;
    double hz[5] = {xovers[0], xovers[1], xovers[2], xovers[3], xovers[4]};
    sonora::dsp::order_crossovers(hz, 5, fs);
    bank.prepare(fs, 6, hz);
    std::vector<double> y(x.size());
    double b[6];
    for (std::size_t i = 0; i < x.size(); ++i) {
        bank.process(0, x[i], b);
        y[i] = b[band];
    }
    return y;
}

Stereo to_stereo(const std::vector<double>& l, const std::vector<double>& r) {
    Stereo s{std::vector<float>(l.size()), std::vector<float>(r.size())};
    for (std::size_t i = 0; i < l.size(); ++i) {
        s.l[i] = static_cast<float>(l[i]);
        s.r[i] = static_cast<float>(r[i]);
    }
    return s;
}

double BandStats::balance_db() const { return 10.0 * std::log10(pr / pl); }
double BandStats::correlation() const { return plr / std::sqrt(pl * pr); }

BandStats band_stats(const Stereo& s, double fs, std::uint32_t band, std::size_t from, std::size_t to,
                     const double* xovers) {
    const std::vector<double> l = band_of(std::vector<double>(s.l.begin(), s.l.end()), fs, band, xovers);
    const std::vector<double> r = band_of(std::vector<double>(s.r.begin(), s.r.end()), fs, band, xovers);
    BandStats st;
    for (std::size_t i = from; i < to; ++i) {
        st.pl += l[i] * l[i];
        st.pr += r[i] * r[i];
        st.plr += l[i] * r[i];
    }
    const double n = static_cast<double>(to - from);
    st.pl /= n;
    st.pr /= n;
    st.plr /= n;
    return st;
}

bool all_finite_normal(const Stereo& s) {
    for (const auto* ch : {&s.l, &s.r}) {
        for (float v : *ch) {
            if (!std::isfinite(v)) return false;
            if (v != 0.0f && std::fpclassify(v) == FP_SUBNORMAL) return false;
        }
    }
    return true;
}

double db(double power_ratio) { return 10.0 * std::log10(power_ratio); }

}  // namespace sl_test

int main() {
    sl_test::processor_tests();
    sl_test::band_tests();
    if (sl_test::g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", sl_test::g_failed);
        return 1;
    }
    std::printf("dsp_stereo_lock: all checks passed\n");
    return 0;
}
