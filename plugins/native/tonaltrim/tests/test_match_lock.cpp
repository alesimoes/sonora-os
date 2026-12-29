// SPDX-License-Identifier: GPL-3.0-or-later
//
// Match's lock (ADR-0385 amendment 4). The owner heard a guitar's timbre move
// through the song: the mean Match learns from never stops. Here the programme
// changes its spectrum half way, and
//   - unlocked, the correction follows it (what was heard);
//   - locked, the gains are the same numbers and the realised response the same,
//     whatever moment of the background job the lock came at;
//   - a change of depth, range or target while locked is designed from the
//     measurement as it was, and the average forgets nothing;
//   - locked before 8 s, Match learns until its first correction and holds it;
//   - unlocked again, it goes on from what it had;
//   - a locked session, saved and opened, has the filter from its first sample.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "check.h"
#include "match_helpers.h"
#include "sonora/native/state.h"
#include "sonora/native/tonaltrim.h"

using namespace mt_test;
namespace fs = std::filesystem;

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
constexpr std::uint32_t kPeriod = 1u << 17, kBlock = 256;

double bump_db(double f, double fc, double db) {
    const double x = std::log2(f / fc) / 0.6;
    return db * std::exp(-0.5 * x * x);
}
// The verse has its weight at 200 Hz, the chorus at 2 kHz.
double verse(double f) { return std::pow(10.0, bump_db(f, 200.0, 8.0) / 10.0) / f; }
double chorus(double f) { return std::pow(10.0, bump_db(f, 2000.0, 8.0) / 10.0) / f; }
double target_db(double f) { return -10.0 * std::log10(f) - std::log2(f / 700.0); }

struct Programme {
    std::vector<float> a, b;
};

const Programme& programme() {
    static const Programme p = [] {
        const double scale = 0.1 / rms_of(shaped_multisine(kPeriod, kRate, verse, 1.0, 5));
        return Programme{shaped_multisine(kPeriod, kRate, verse, scale, 5), shaped_multisine(kPeriod, kRate, chorus, scale, 6)};
    }();
    return p;
}

MatchParams params(double average = 600.0) {
    MatchParams p;
    p.average_seconds = average;  // 600: far from settled, as in a song's first pass
    return p;
}

void start(MatchEngine& e, const MatchParams& p) {
    if (!e.prepare(kRate, 1)) std::abort();
    e.set_params(p);
    e.set_level_neutral(true);
    std::vector<double> t(e.grid_size());
    for (std::uint32_t i = 0; i < e.grid_size(); ++i) t[i] = target_db(e.grid_hz()[i]);
    e.set_target(t.data(), nullptr);
}

double most_apart(const std::vector<double>& a, const std::vector<double>& b) {
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(a[i] - b[i]));
    return worst;
}

const std::vector<double> kProbe = {100.0, 200.0, 400.0, 800.0, 1500.0, 2000.0, 3000.0, 5000.0};

int locked_holds_unlocked_drifts() {
    MatchEngine open, locked;
    start(open, params());
    start(locked, params());
    run_mono(open, programme().a, 10.0, kBlock);
    run_mono(locked, programme().a, 10.0, kBlock);
    locked.set_lock(true);
    const std::vector<double> gains = locked.applied_db();
    const double makeup = locked.makeup_db();
    const std::vector<double> before = realised_db(locked, kProbe);
    const std::vector<double> learned = locked.learned_db();
    const std::uint64_t designs = locked.designs();
    CHECK(locked.held());
    CHECK(most_apart(gains, std::vector<double>(gains.size(), 0.0)) > 2.0);  // there is a correction to hold
    run_mono(open, programme().b, 12.0, kBlock);
    run_mono(locked, programme().b, 12.0, kBlock);
    const double drift = most_apart(open.applied_db(), gains);
    std::printf("the programme changes: unlocked moves %.2f dB, locked %.2g dB\n", drift,
                most_apart(locked.applied_db(), gains));
    CHECK(drift > 2.0);
    CHECK(locked.applied_db() == gains && locked.learned_db() == learned);
    CHECK(locked.makeup_db() == makeup && locked.designs() == designs);
    CHECK_LE(most_apart(realised_db(locked, kProbe), before), 1e-4, "locked: realised response before and after (dB)");

    // Unlocked: the same mean goes on, it does not start again.
    const std::uint64_t frames = locked.frames_measured();
    locked.set_lock(false);
    run_mono(locked, programme().b, 6.0, kBlock);
    CHECK(locked.frames_measured() > frames);
    CHECK(most_apart(locked.applied_db(), gains) > 0.5);
    CHECK(most_apart(locked.applied_db(), gains) < drift);
    return 0;
}

// Locked at many points of the background job (a design at nearly every hop):
// what is applied at that moment is what stays.
int any_moment() {
    MatchEngine e;
    MatchParams p = params();
    p.update_seconds = 0.25;
    start(e, p);
    run_mono(e, programme().a, 9.0, kBlock);
    std::uint64_t moved = 0;
    for (int i = 0; i < 48; ++i) {
        // 128 samples a step of the job; the odd count walks through its phases.
        run_mono(e, i % 2 == 0 ? programme().b : programme().a, (128.0 * (131 + 7 * i)) / kRate, 128);
        const std::vector<double> then = e.applied_db();
        const std::uint64_t designs = e.designs();
        e.set_lock(true);
        const std::vector<double> measured = e.learned_db();
        run_mono(e, programme().b, 0.3, 128);
        CHECK(e.applied_db() == then && e.learned_db() == measured);
        moved += e.designs() - designs;
        // The held numbers are the filter's own: designed again, it is the same.
        e.set_level_neutral(false);
        run_mono(e, programme().b, 0.3, 128);
        CHECK(e.applied_db() == then);
        e.set_level_neutral(true);
        run_mono(e, programme().b, 0.3, 128);
        CHECK(e.applied_db() == then);
        e.set_lock(false);
    }
    std::printf("locked at 48 moments: %llu had a design under way, the gains never moved\n",
                static_cast<unsigned long long>(moved));
    CHECK(moved > 0);  // the test did reach the middle of a job
    return 0;
}

int settings_use_the_held_measurement() {
    MatchEngine e, same;
    start(e, params());
    run_mono(e, programme().a, 10.0, kBlock);
    e.set_lock(true);
    const std::vector<double> learned = e.learned_db();
    start(same, params());
    same.set_lock(true);
    same.set_learned(learned.data(), e.learned_frames(), e.learned_outside().data());
    MatchParams p = params(20.0);  // a new average too: it forgets nothing
    p.depth = 0.5;
    p.range_db = 3.0;
    std::vector<double> t(e.grid_size());
    for (std::uint32_t i = 0; i < e.grid_size(); ++i) t[i] = target_db(e.grid_hz()[i]) + bump_db(e.grid_hz()[i], 1000.0, 6.0);
    const std::vector<double> before = e.applied_db();
    for (MatchEngine* m : {&e, &same}) {
        m->set_params(p);
        m->set_target(t.data(), nullptr);
        run_mono(*m, programme().b, 4.0, kBlock);
    }
    CHECK(e.learned_db() == learned);
    CHECK(most_apart(e.applied_db(), before) > 1.0);
    CHECK_LE(most_apart(e.applied_db(), same.applied_db()), 1e-6, "locked: a new setting against the held measurement's own design (dB)");
    return 0;
}

int locked_too_early() {
    MatchEngine e;
    start(e, params());
    e.set_lock(true);
    run_mono(e, programme().a, 6.0, kBlock);
    CHECK(!e.held());
    CHECK(most_apart(e.applied_db(), std::vector<double>(e.grid_size(), 0.0)) == 0.0);
    run_mono(e, programme().a, 4.0, kBlock);
    CHECK(e.held());
    const std::vector<double> first = e.applied_db();
    const std::uint64_t designs = e.designs();
    CHECK(most_apart(first, std::vector<double>(first.size(), 0.0)) > 2.0);
    run_mono(e, programme().b, 6.0, kBlock);
    CHECK(e.applied_db() == first && e.designs() == designs);
    return 0;
}

// --- through the processor ----------------------------------------------------

using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;

std::vector<float> render(Processor& p, const std::vector<float>& x) {
    std::vector<float> y(x.size());
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x.size(); pos += kBlock) {
        const float* in[1] = {&x[pos]};
        float* out[1] = {&y[pos]};
        const AudioBuffers io{in, out, nullptr, 1, 0, kBlock};
        g_counting.store(true);
        p.process(io, nullptr, 0, tr);
        g_counting.store(false);
    }
    return y;
}

std::vector<float> seconds_of(const std::vector<float>& loop, double seconds) {
    std::vector<float> x(static_cast<std::size_t>(seconds * kRate) / kBlock * kBlock);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = loop[i % loop.size()];
    return x;
}

// The response to an impulse in the very next sample.
std::vector<float> impulse(Processor& p) {
    std::vector<float> x(8192 + 2 * kBlock, 0.0f);
    x[0] = 0.5f;
    return render(p, x);
}

double most_apart(const std::vector<float>& a, const std::vector<float>& b) {
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
    return worst;
}

int saved_and_opened(const fs::path& dir) {
    const std::string file = (dir / "target.json").string();
    {
        std::string hz, db;
        for (int i = 0; i < 300; ++i) {
            const double f = 60.0 * std::pow(150.0, i / 299.0);
            hz += (i ? "," : "") + std::to_string(f);
            db += (i ? "," : "") + std::to_string(target_db(f));
        }
        std::ofstream(file) << "{\"bands_hz\":[" << hz << "],\"db\":[" << db << "]}";
    }
    auto p = make_tonaltrim();
    std::string err;
    CHECK(p->param(kMatchLock) == 0.0f);
    p->set_param(kMode, 1.0f);
    p->set_param(kTarget, 3.0f);
    p->set_param(kMatchAverage, 600.0f);
    CHECK(p->files()->load(0, file, err));
    CHECK(p->prepare(kRate, kBlock, 1));
    render(*p, seconds_of(programme().a, 10.0));
    CHECK(p->state_data()->save_data().empty());  // not settled: nothing would be saved
    p->set_param(kMatchLock, 1.0f);
    render(*p, seconds_of(programme().b, 1.0));
    const std::string state = save_state(*p);
    CHECK(!p->state_data()->save_data().empty());
    const std::vector<float> quiet(48000 / kBlock * kBlock, 0.0f);
    render(*p, quiet);
    const std::vector<float> original = impulse(*p);

    auto q = make_tonaltrim();
    CHECK(load_state(*q, state, err));
    CHECK(q->param(kMatchLock) == 1.0f);
    CHECK(q->prepare(kRate, kBlock, 1));
    const std::vector<float> first = impulse(*q);
    auto flat = make_tonaltrim();
    flat->set_param(kMode, 1.0f);
    CHECK(flat->prepare(kRate, kBlock, 1));
    const double corrected = most_apart(impulse(*flat), original);
    std::printf("opened locked: impulse at sample 0 differs by %.2g from the saved filter's (flat: %.2g)\n",
                most_apart(first, original), corrected);
    // The correction is a few dB at low frequencies: little in any one sample of
    // the response, so the bar on the difference is hundreds of times under it.
    CHECK(corrected > 0.005);
    // The state keeps 0.001 dB per point.
    CHECK_LE(most_apart(first, original), 1e-5, "opened locked: first-sample impulse response against the saved one");
    render(*q, seconds_of(programme().b, 10.0));
    CHECK(save_state(*q) == state);
    render(*q, quiet);
    CHECK_LE(most_apart(impulse(*q), first), 1e-6, "opened locked: impulse response 10 s of other programme later");
    CHECK(g_allocations.load() == 0);
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_match_lock_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&programme())));
    fs::create_directories(dir);
    int r = locked_holds_unlocked_drifts();
    r = r != 0 ? r : any_moment();
    r = r != 0 ? r : settings_use_the_held_measurement();
    r = r != 0 ? r : locked_too_early();
    r = r != 0 ? r : saved_and_opened(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_match_lock: pass\n");
    return r;
}
