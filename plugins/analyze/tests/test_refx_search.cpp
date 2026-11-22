// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX search and its grades (ADR-0339, plan §7 T4, T6, and the
// leak caps of §5.1) on stems rendered by OUR processors with known settings,
// so every truth is known. Nothing recorded, nothing licensed.
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>

#include "refx_descriptors.h"
#include "refx_renderer.h"
#include "refx_search.h"
#include "refx_sources.h"
#include "refx_synth.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

constexpr double kRate = 48000.0;

class CountingRenderer final : public RefxChainRenderer {
public:
    explicit CountingRenderer(RefxChainRenderer& inner) : inner_(inner) {}
    bool render(const std::vector<RefxChainStep>& s, const RefxStereo& d, RefxStereo& o, std::string& e) override {
        ++renders;
        return inner_.render(s, d, o, e);
    }
    int renders = 0;

private:
    RefxChainRenderer& inner_;
};

struct Rig {
    RefxWidthDescriptor width;
    RefxReverbDescriptor reverb;
    RefxModulationDescriptor modulation;
    RefxNativeRenderer renderer;
    std::vector<RefxDescriptor*> all{&width, &reverb, &modulation};
};

// The request a pipeline would build for a stem our chain made: its audio,
// and every descriptor's measurement as the warm start.
bool request_for(Rig& rig, const RefxStereo& wet, double leak_db, RefxSearchRequest& req) {
    std::string error;
    req = RefxSearchRequest{};
    req.target = {RefxRole::Vocal, wet, leak_db, 1.0};
    for (RefxDescriptor* d : rig.all) {
        RefxEffect e;
        if (!d->describe(req.target, 0.0, e, error)) return false;
        req.warm_start.push_back(e);
    }
    return true;
}

bool make_request(Rig& rig, const RefxChainStep& step, const RefxStereo& dry, double leak_db, RefxSearchRequest& req) {
    RefxStereo wet;
    std::string error;
    return rig.renderer.render({step}, dry, wet, error) && request_for(rig, wet, leak_db, req);
}

const RefxEffect* effect_of(const RefxSearchResult& r, RefxKind k) {
    for (const auto& e : r.effects)
        if (e.kind == k) return &e;
    return nullptr;
}

const RefxChainStep* step_of(const RefxSearchResult& r, const char* plugin) {
    for (const auto& s : r.chain)
        if (s.plugin_id == plugin) return &s;
    return nullptr;
}

double value(const RefxChainStep& s, const char* id) {
    for (const auto& p : s.params)
        if (p.id == id) return p.value;
    return -1e9;
}

bool run(Rig& rig, const RefxSearchRequest& req, RefxSearchResult& out, int max_renders = 60,
         const std::atomic<bool>* cancel = nullptr, std::string* err = nullptr) {
    RefxCmaSearcher::Options o;
    o.max_renders = max_renders;
    RefxCmaSearcher searcher(o);
    RunOptions run;
    run.cancel = cancel;
    std::string error;
    const bool ok = searcher.search(req, rig.renderer, rig.all, run, out, error);
    if (err) *err = error;
    return ok;
}

// What the search said, for the log of a failing run.
void dump(const char* label, const RefxSearchResult& r) {
    for (const auto& e : r.effects)
        std::fprintf(stderr, "  [%s] %s: %s (%s), %s\n", label, refx_kind_name(e.kind), refx_grade_name(e.grade),
                     refx_method_name(e.method), e.reason.c_str());
    for (const auto& u : r.unreached) std::fprintf(stderr, "  [%s] unreached: %s\n", label, u.c_str());
    std::fprintf(stderr, "  [%s] %d renders, distance %.3f\n", label, r.iterations, r.distance);
}

struct Timer {
    const char* name;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~Timer() {
        std::fprintf(stderr, "  [time] %s: %.1f s\n", name,
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
};

RefxChainStep reverb_step() {
    return {RefxRole::Vocal, "reverb",
            {{"decay", 1.5}, {"predelay", 10.0}, {"size", 70.0}, {"low_cut", 150.0}, {"mix", 100.0}}};
}

void test_width_known() {
    Timer timer{"test_width_known"};
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, {RefxRole::Vocal, "imager",
                             {{"low_xover", 250.0}, {"high_xover", 4000.0}, {"width_low", 80.0}, {"width_mid", 150.0}, {"width_high", 120.0}}},
                       refx::wide_noise(kRate, 11), -40.0, req),
          "width: request builds");
    RefxSearchResult res;
    check(run(rig, req, res), "width: search runs");
    dump("width", res);
    const RefxEffect* e = effect_of(res, RefxKind::Width);
    check(e && e->method == RefxMethod::Search, "width: refined by search");
    check(e && e->grade == RefxGrade::Matched, "width: Matched on a clean stem of known image");
    const RefxChainStep* s = step_of(res, "imager");
    check(s != nullptr, "width: an imager step is proposed");
    if (s) {
        check(std::fabs(value(*s, "width_mid") - 150.0) < 15.0, "width: mid width within 15 points of 150");
        // The low region holds about 1 % of a white source's energy, so its side/mid reads noisier (about 1 dB).
        check(std::fabs(value(*s, "width_low") - 80.0) < 25.0, "width: low width within 25 points of 80");
        check(std::fabs(value(*s, "width_high") - 120.0) < 15.0, "width: high width within 15 points of 120");
    }
}

void test_reverb_known_and_caps() {
    Timer timer{"test_reverb_known_and_caps"};
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, reverb_step(), refx::burst_train(kRate, 21), -40.0, req), "reverb: request builds");
    RefxSearchResult res;
    check(run(rig, req, res, 24), "reverb: search runs");
    dump("reverb", res);
    for (const auto& w : req.warm_start) std::fprintf(stderr, "  [reverb] warm %s %s: %s\n", refx_kind_name(w.kind), refx_grade_name(w.grade), w.reason.c_str());
    const RefxEffect* e = effect_of(res, RefxKind::Reverb);
    check(e && e->grade != RefxGrade::NotReached, "reverb: a reverb of known decay is reached");
    const RefxChainStep* s = step_of(res, "reverb");
    check(s != nullptr, "reverb: a reverb step is proposed");
    if (s) {
        check(std::fabs(value(*s, "decay") / 1.5 - 1.0) < 0.25, "reverb: decay within 25 % of 1.5 s");
        check(value(*s, "mix") <= 25.0 && value(*s, "low_cut") >= 150.0, "reverb: wet and low cut inside the hard limits");
    }

    // Determinism (plan T6): the same request twice, the same result.
    RefxSearchResult again;
    check(run(rig, req, again, 24), "reverb: second run");
    check(again.chain.size() == res.chain.size() && again.distance == res.distance &&
              again.iterations == res.iterations && again.effects.size() == res.effects.size(),
          "determinism: same request, same result");
    if (s && step_of(again, "reverb")) check(value(*step_of(again, "reverb"), "decay") == value(*s, "decay"), "determinism: same decay");

    // Leak caps (plan §5.1): -9 dB caps at Approximate, -5 dB is not reached
    // for a time-based effect, and the row says why without blaming the chain.
    RefxSearchRequest leaky = req;
    leaky.target.leak_db = -9.0;
    RefxSearchResult capped;
    check(run(rig, leaky, capped, 24), "leak -9: runs");
    const RefxEffect* c = effect_of(capped, RefxKind::Reverb);
    check(c && (c->grade == RefxGrade::Approximate || c->grade == RefxGrade::NotReached), "leak -9: never better than Approximate");
    leaky.target.leak_db = -5.0;
    RefxSearchResult blocked;
    check(run(rig, leaky, blocked, 24), "leak -5: runs");
    dump("leak-5", blocked);
    const RefxEffect* b = effect_of(blocked, RefxKind::Reverb);
    check(b && b->grade == RefxGrade::NotReached, "leak -5: a time-based effect is not reached");
    check(b && b->reason.find("other stems") != std::string::npos, "leak -5: the reason names the leakage");
    check(step_of(blocked, "reverb") == nullptr, "leak -5: no step is proposed");
    bool blames_chain = false;
    for (const auto& u : blocked.unreached)
        if (u.find("reverb") != std::string::npos || u.find("decay") != std::string::npos) blames_chain = true;
    check(!blames_chain, "leak -5: unreached does not blame the chain for the separation's fault");
}

// The stem is a swept delayed copy made by the test's own formula, not by
// our chorus (the descriptor's known-good fixture: 15 ms, 3 ms, 0.8 Hz): the
// search must find settings of OUR chorus whose render reads the same.
void test_chorus_known() {
    Timer timer{"test_chorus_known"};
    Rig rig;
    RefxSearchRequest req;
    const std::size_t n = 10 * 48000;
    auto x = refx_synth::noise(n + 4096, 3);
    x.resize(n);
    const auto y = refx_synth::chorus(x, 0.7, 15.0, 3.0, 0.8);
    RefxStereo wet;
    wet.sample_rate = kRate;
    wet.left = refx_synth::to_float(y, n, 0.3);
    wet.right = wet.left;
    check(request_for(rig, wet, -40.0, req), "chorus: request builds");
    RefxSearchResult res;
    check(run(rig, req, res), "chorus: search runs");
    dump("chorus", res);
    const RefxEffect* e = effect_of(res, RefxKind::Modulation);
    check(e && e->method == RefxMethod::Search, "chorus: refined by search");
    check(e && e->grade != RefxGrade::NotReached, "chorus: a swept 15 ms copy is within our chorus");
    // Whatever the grade, a step exists exactly when the row is reached.
    check(e && (e->grade != RefxGrade::NotReached) == (step_of(res, "chorus") != nullptr),
          "chorus: a step exists exactly when the row is reached");
    const RefxChainStep* s = step_of(res, "chorus");
    if (s) check(std::fabs(value(*s, "delay") - 15.0) < 3.0, "chorus: delay within 3 ms of 15");
}

void test_unreachable_is_honest() {
    Timer timer{"test_unreachable_is_honest"};
    Rig rig;
    RefxSearchRequest req;
    req.target = {RefxRole::Vocal, refx::steady_noise(kRate, 41, 3.0), -40.0, 1.0};
    RefxEffect e;
    e.kind = RefxKind::Modulation;
    e.grade = RefxGrade::Approximate;
    e.params = {{"delay_ms", 90.0}, {"depth_ms", 0.0}, {"rate_hz", 0.0}};
    req.warm_start.push_back(e);
    RefxSearchResult res;
    check(run(rig, req, res, 12), "unreachable: search runs");
    const RefxEffect* r = effect_of(res, RefxKind::Modulation);
    check(r && r->grade == RefxGrade::NotReached, "unreachable: a 90 ms copy is beyond the chorus");
    check(!res.unreached.empty() && res.unreached[0].find("not reachable with the native chain") == 0,
          "unreachable: says what the chain lacks");
    check(step_of(res, "chorus") == nullptr, "unreachable: no step for a row not reached");
}

void test_mono_dry_cannot_widen() {
    Timer timer{"test_mono_dry_cannot_widen"};
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, {RefxRole::Vocal, "imager", {{"width_low", 150.0}, {"width_mid", 150.0}, {"width_high", 150.0}}},
                       refx::wide_noise(kRate, 51), -40.0, req),
          "mono dry: request builds");
    req.dry = refx::steady_noise(kRate, 52);  // the operator's track is mono
    RefxSearchResult res;
    check(run(rig, req, res, 12), "mono dry: search runs");
    const RefxEffect* e = effect_of(res, RefxKind::Width);
    check(e && e->grade == RefxGrade::NotReached, "mono dry: the imager cannot widen it, Not reached");
    check(!res.unreached.empty(), "mono dry: unreached says so");
}

void test_budget_and_cancel() {
    Timer timer{"test_budget_and_cancel"};
    Rig rig;
    CountingRenderer counting(rig.renderer);
    RefxSearchRequest req;
    check(make_request(rig, {RefxRole::Vocal, "chorus", {{"delay", 14.0}, {"depth", 3.0}, {"rate", 1.5}, {"voices", 1.0}, {"spread", 0.0}, {"mix", 50.0}}},
                       refx::steady_noise(kRate, 61, 6.0), -40.0, req),
          "budget: request builds");
    // A start that cannot match (the descriptor's reading of the delay is off)
    // forces generations; the budget must still hold.
    for (auto& e : req.warm_start)
        if (e.kind == RefxKind::Modulation)
            for (auto& p : e.params)
                if (p.id == "delay_ms") p.value += 6.0;
    RefxCmaSearcher::Options o;
    o.max_renders = 7;
    RefxCmaSearcher searcher(o);
    RunOptions ro;
    RefxSearchResult res;
    std::string error;
    check(searcher.search(req, counting, rig.all, ro, res, error), "budget: search runs");
    check(counting.renders <= 7 && counting.renders >= 1, "budget: renders stay within the budget");
    check(res.iterations == counting.renders, "budget: iterations count the renders");

    std::atomic<bool> stop{true};
    RefxSearchResult none;
    std::string why;
    check(!run(rig, req, none, 12, &stop, &why) && why == "cancelled", "cancel: stops with 'cancelled'");
}

}  // namespace

int main() {
    test_width_known();
    test_reverb_known_and_caps();
    test_chorus_known();
    test_unreachable_is_honest();
    test_mono_dry_cannot_widen();
    test_budget_and_cancel();
    if (g_failures) std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
