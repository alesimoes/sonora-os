// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>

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

namespace ch_test {

using namespace sonora::native;

int g_failed = 0;

std::unique_ptr<Processor> make(const Settings& s, std::uint32_t channels) {
    auto p = make_channel();
    for (const Setting& x : s) p->set_param(x.index, x.value);
    CHECK(p->prepare(kFs, 512, channels));
    return p;
}

Signal sine(double seconds, double hz, double db) {
    Signal v(static_cast<std::size_t>(seconds * kFs));
    const double a = std::pow(10.0, db / 20.0);
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(a * std::sin(2.0 * kPi * hz * i / kFs));
    return v;
}

Signal square(double seconds, double hz, double db) {
    Signal v = sine(seconds, hz, 0.0);
    const float a = static_cast<float>(std::pow(10.0, db / 20.0));
    for (float& x : v) x = x >= 0.0f ? a : -a;
    return v;
}

Signal concat(const Signal& a, const Signal& b) {
    Signal v = a;
    v.insert(v.end(), b.begin(), b.end());
    return v;
}

Signal run(Processor& p, const Signal& in, std::uint32_t block, const std::vector<ParamEvent>& events,
           const Signal* key, long* allocations) {
    Signal out(in.size(), 0.0f);
    std::vector<ParamEvent> here;
    here.reserve(events.size());
    for (std::size_t pos = 0; pos < in.size(); pos += block) {
        const auto m = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - pos));
        here.clear();
        for (const ParamEvent& e : events)
            if (e.offset >= pos && e.offset < pos + m)
                here.push_back({static_cast<std::uint32_t>(e.offset - pos), e.index, e.value});
        const float* i[1] = {in.data() + pos};
        const float* s[1] = {key != nullptr ? key->data() + pos : nullptr};
        float* o[1] = {out.data() + pos};
        const long before = g_allocations.load();
        t_counting = true;
        p.process(AudioBuffers{i, o, key != nullptr ? s : nullptr, 1u, key != nullptr ? 1u : 0u, m}, here.data(),
                  static_cast<std::uint32_t>(here.size()), Transport{});
        t_counting = false;
        if (allocations != nullptr) *allocations += g_allocations.load() - before;
    }
    return out;
}

Signal run(const Settings& s, const Signal& in) {
    auto p = make(s);
    return run(*p, in);
}

double to_db(double gain) { return 20.0 * std::log10(std::fabs(gain) + 1e-30); }

double level_change_db(const Signal& in, const Signal& out) {
    double a = 0.0, b = 0.0;
    for (std::size_t i = in.size() * 3 / 4; i < in.size(); ++i) {
        a += static_cast<double>(in[i]) * in[i];
        b += static_cast<double>(out[i]) * out[i];
    }
    return 10.0 * std::log10((b + 1e-30) / (a + 1e-30));
}

double gain_at(const Settings& s, double hz) {
    const Signal x = sine(1.0, hz, -30.0);
    return level_change_db(x, run(s, x));
}

double gain_sample_db(const Signal& in, const Signal& out, std::size_t i) {
    return to_db(out[i] / in[i]);
}

}  // namespace ch_test

int main() {
    ch_test::table_tests();
    ch_test::eq_tests();
    ch_test::dynamics_tests();
    ch_test::routing_tests();
    ch_test::controls_tests();
    if (ch_test::g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", ch_test::g_failed);
        return 1;
    }
    std::printf("dsp_channel: all checks passed\n");
    return 0;
}
