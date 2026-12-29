// SPDX-License-Identifier: GPL-3.0-or-later
//
// Analyze (ADR-0356 section 20): once it has measured, the correction is one
// static filter. Here the programme goes from dark to bright afterwards, and
//   - the impulse response is the same before and after, and after reset();
//   - a saved and reopened instance has that response from its first sample,
//     also when the host hands the count over only after prepare();
//   - a second press measures again; switched off, it follows as before;
//   - process() does not allocate.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace sonora::native;
using namespace sonora::native::finisher_params;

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

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kBlock = 256;

std::vector<float> noise(double seconds, double pole, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    std::vector<float> x(static_cast<std::size_t>(seconds * kRate) / kBlock * kBlock);
    double y = 0.0;
    for (float& v : x) {
        y = pole * y + (1.0 - pole) * u(rng);
        v = static_cast<float>(0.2 * y * std::sqrt((1.0 + pole) / (1.0 - pole)));
    }
    return x;
}
std::vector<float> dark(double s) { return noise(s, 0.9, 1); }
std::vector<float> bright(double s) { return noise(s, -0.6, 2); }

std::vector<float> render(Processor& p, const std::vector<float>& x) {
    std::vector<float> l(x.size()), r(x.size());
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x.size(); pos += kBlock) {
        const float* in[2] = {&x[pos], &x[pos]};
        float* out[2] = {&l[pos], &r[pos]};
        const AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        g_counting.store(true);
        p.process(io, nullptr, 0, tr);
        g_counting.store(false);
    }
    return l;
}

std::vector<float> impulse(Processor& p) {
    std::vector<float> x(64 * kBlock, 0.0f);
    x[0] = 0.25f;
    return render(p, x);
}
// Silence, then an impulse: the filter in force, without a tail of before.
std::vector<float> response(Processor& p) {
    render(p, std::vector<float>(96000 / kBlock * kBlock, 0.0f));
    return impulse(p);
}

double most_apart(const std::vector<float>& a, const std::vector<float>& b) {
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
    return worst;
}

std::unique_ptr<Processor> make(bool prepared = true) {
    auto p = make_finisher();
    p->set_param(kDynamics, 0.0f);
    p->set_param(kGuard, 0.0f);
    p->set_param(kDepth, 100.0f);
    p->set_param(kRange, 6.0f);
    if (prepared && !p->prepare(kRate, kBlock, 2)) std::abort();
    return p;
}

int static_after_analyze() {
    auto p = make();
    auto flat = make();
    render(*p, dark(3.0));
    p->set_param(kMasterHold, 1.0f);
    render(*p, dark(4.0));
    CHECK(p->state_data()->save_data().empty());  // still measuring
    render(*p, dark(9.0));
    CHECK(!p->state_data()->save_data().empty());
    const std::vector<float> held = response(*p);
    const double corrected = most_apart(held, response(*flat));
    std::printf("analysed: the correction moves the impulse response by %.3g\n", corrected);
    CHECK(corrected > 0.002);
    render(*p, bright(12.0));
    CHECK_LE(most_apart(response(*p), held), 1e-6, "held: response after 12 s of another programme");
    p->reset();
    CHECK_LE(most_apart(impulse(*p), held), 1e-6, "held: first response after reset()");

    const std::string state = save_state(*p);
    std::string err;
    // The state as a host loads it, and as a host that sets the values late.
    auto q = make(false);
    CHECK(load_state(*q, state, err));
    CHECK(q->param(kMasterHold) == 1.0f);
    CHECK(q->prepare(kRate, kBlock, 2));
    CHECK_LE(most_apart(impulse(*q), held), 1e-6, "reopened: response from the first sample");
    render(*q, bright(12.0));
    CHECK(q->state_data()->save_data() == p->state_data()->save_data());
    auto late = make();
    CHECK(late->state_data()->load_data(p->state_data()->save_data(), err));
    late->set_param(kMasterHold, 1.0f);
    render(*late, std::vector<float>(96000 / kBlock * kBlock, 0.0f));
    CHECK_LE(most_apart(impulse(*late), held), 1e-6, "values after prepare(): the same response");

    // Amount still acts on what is held.
    q->set_param(kDepth, 0.0f);
    CHECK(most_apart(response(*q), held) > 0.001);
    // A second press measures again, of what plays now.
    p->set_param(kMasterHold, 2.0f);
    render(*p, bright(12.0));
    CHECK(most_apart(response(*p), held) > 0.002);
    // Off: nothing is held and nothing saved.
    p->set_param(kMasterHold, 0.0f);
    render(*p, bright(1.0));
    CHECK(p->state_data()->save_data().empty());
    CHECK(!p->state_data()->load_data("finisher-hold 1 7", err));
    CHECK(g_allocations.load() == 0);
    return 0;
}

}  // namespace

int main() {
    const int r = static_after_analyze();
    if (r == 0) std::printf("test_native_finisher_hold: pass\n");
    return r;
}
