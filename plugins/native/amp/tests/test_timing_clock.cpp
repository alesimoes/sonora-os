// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp's load-time timing reads the loading thread's CPU clock, not the
// wall clock (amp_timing_clock.h). With an injected clock:
//  (a) wall-clock spikes with no extra CPU (a preempted thread, the same
//      blocks in every run so the per-block minimum cannot hide them) do not
//      refuse a capture on the real class-E budget;
//  (b) a CPU cost over the budget is still refused, with the same message;
//  (c) without a thread CPU clock the timing falls back to the wall clock,
//      says so in the status and in a refusal.
// The identity capture costs nothing real; every figure comes from the fake.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#include "sonora/native/amp.h"
#include "suite_models.h"

namespace {

using namespace sonora::native;

int failures = 0;

void check(bool ok, const char* what, const std::string& note = {}) {
    std::printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what, note.empty() ? "" : ": ", note.c_str());
    if (!ok) ++failures;
}

// Each read advances by the cost of one block, so a block (t1 - t0)
// measures `cpu_step_ns` or `wall_step_ns`. Every `spike_every`-th wall
// block carries a preemption of `spike_ns` on top.
class FakeClock final : public amp::TimingClock {
public:
    std::int64_t cpu_step_ns = 10'000;
    std::int64_t wall_step_ns = 10'000;
    std::int64_t spike_ns = 0;
    int spike_every = 0;
    bool has_cpu = true;
    int cpu_reads = 0, wall_reads = 0;

    bool thread_cpu_ns(std::int64_t* ns) override {
        if (!has_cpu) return false;
        ++cpu_reads;
        cpu_ += cpu_step_ns;
        *ns = cpu_;
        return true;
    }
    std::int64_t wall_ns() override {
        ++wall_reads;
        // Reads come in pairs around one block; a spike lands inside the pair.
        const bool second = (wall_reads % 2) == 0;
        const int block = (wall_reads - 1) / 2 % amp::kTimedBlocks;
        wall_ += wall_step_ns;
        if (second && spike_every > 0 && block % spike_every == 0) wall_ += spike_ns;
        return wall_;
    }

private:
    std::int64_t cpu_ = 0, wall_ = 0;
};

Amp::LoadResult load(std::shared_ptr<FakeClock> owner, std::string& msg, amp::Status* st) {
    auto p = make_amp();
    p->set_timing_clock(std::move(owner));
    const auto r = p->load_capture(suites::amp_test::identity(48000.0), msg);
    *st = p->status();
    return r;
}

std::string fig(double us) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f", us);
    return b;
}

void preemption_is_not_cost() {
    auto c = std::make_shared<FakeClock>();
    c->cpu_step_ns = 20'000;
    c->wall_step_ns = 20'000;
    c->spike_ns = 5'000'000;  // 5 ms preempted, in every run
    c->spike_every = 40;
    std::string msg;
    amp::Status st;
    const auto r = load(c, msg, &st);
    check(r == Amp::LoadResult::Ok, "(a) wall-clock spikes without CPU cost: loaded", msg);
    check(st.cpu_timed, "(a) timed on the thread's CPU clock");
    check(st.max_us < 25.0, "(a) the figure is the CPU cost", fig(st.max_us) + " us");
}

void real_cost_is_refused() {
    const amp::Budget b;  // class E, doubled under sanitizers (amp.h)
    const double cost_us = 1.2 * b.max_us;  // over both bars
    auto c = std::make_shared<FakeClock>();
    c->cpu_step_ns = static_cast<std::int64_t>(cost_us * 1000.0);
    std::string msg;
    amp::Status st;
    const auto r = load(c, msg, &st);
    const std::string want = "capture refused: on this machine it takes " + fig(cost_us) +
                             " us per 128-sample block (p99.9) and " + fig(cost_us) +
                             " us at most, over the class E budget of " +
                             fig(b.p999_us) + " us and " + fig(b.max_us) +
                             " us (timing stopped once the budget was clearly exceeded)";
    check(r == Amp::LoadResult::Refused, "(b) CPU cost over budget: refused", msg);
    check(msg == want, "(b) today's message", msg);
}

void falls_back_to_wall() {
    auto c = std::make_shared<FakeClock>();
    c->has_cpu = false;
    c->wall_step_ns = 20'000;
    std::string msg;
    amp::Status st;
    auto r = load(c, msg, &st);
    check(r == Amp::LoadResult::Ok, "(c) no thread clock, cheap on the wall clock: loaded", msg);
    check(!st.cpu_timed && c->wall_reads > 0, "(c) status says wall clock");

    auto d = std::make_shared<FakeClock>();
    d->has_cpu = false;
    d->wall_step_ns = static_cast<std::int64_t>(1200.0 * amp::Budget{}.max_us);
    r = load(d, msg, &st);
    check(r == Amp::LoadResult::Refused, "(c) no thread clock, over budget on the wall clock: refused", msg);
    check(msg.find("timed on the wall clock") != std::string::npos, "(c) the refusal names the fallback", msg);
}

}  // namespace

int main() {
    preemption_is_not_cost();
    real_cost_is_refused();
    falls_back_to_wall();
    std::printf("%s\n", failures == 0 ? "all passed" : "FAILED");
    return failures == 0 ? 0 : 1;
}
