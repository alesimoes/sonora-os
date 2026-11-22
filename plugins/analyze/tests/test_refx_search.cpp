// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX search and its grades (ADR-0339, plan §7 T4, T6, and the
// leak caps of §5.1) on stems rendered by OUR processors with known settings,
// so every truth is known. Nothing recorded, nothing licensed.
#include <atomic>
#include <cmath>
#include <cstdio>

#include "refx_descriptors.h"
#include "refx_renderer.h"
#include "refx_search.h"
#include "refx_sources.h"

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
bool make_request(Rig& rig, const RefxChainStep& step, const RefxStereo& dry, double leak_db, RefxSearchRequest& req) {
    RefxStereo wet;
    std::string error;
    if (!rig.renderer.render({step}, dry, wet, error)) return false;
    req = RefxSearchRequest{};
    req.target = {RefxRole::Vocal, wet, leak_db, 1.0};
    for (RefxDescriptor* d : rig.all) {
        RefxEffect e;
        if (!d->describe(req.target, 0.0, e, error)) return false;
        req.warm_start.push_back(e);
    }
    return true;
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

RefxChainStep reverb_step() {
    return {RefxRole::Vocal, "reverb",
            {{"decay", 1.5}, {"predelay", 10.0}, {"size", 70.0}, {"low_cut", 150.0}, {"mix", 100.0}}};
}

void test_width_known() {
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, {RefxRole::Vocal, "imager",
                             {{"low_xover", 250.0}, {"high_xover", 4000.0}, {"width_low", 80.0}, {"width_mid", 150.0}, {"width_high", 120.0}}},
                       refx::wide_noise(kRate, 11), -40.0, req),
          "width: request builds");
    RefxSearchResult res;
    check(run(rig, req, res), "width: search runs");
    const RefxEffect* e = effect_of(res, RefxKind::Width);
    check(e && e->method == RefxMethod::Search, "width: refined by search");
    check(e && e->grade == RefxGrade::Matched, "width: Matched on a clean stem of known image");
    const RefxChainStep* s = step_of(res, "imager");
    check(s != nullptr, "width: an imager step is proposed");
    if (s) {
        check(std::fabs(value(*s, "width_mid") - 150.0) < 15.0, "width: mid width within 15 points of 150");
        check(std::fabs(value(*s, "width_low") - 80.0) < 15.0, "width: low width within 15 points of 80");
        check(std::fabs(value(*s, "width_high") - 120.0) < 15.0, "width: high width within 15 points of 120");
    }
}

void test_reverb_known_and_caps() {
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, reverb_step(), refx::burst_train(kRate, 21), -40.0, req), "reverb: request builds");
    RefxSearchResult res;
    check(run(rig, req, res), "reverb: search runs");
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
    check(run(rig, req, again), "reverb: second run");
    check(again.chain.size() == res.chain.size() && again.distance == res.distance &&
              again.iterations == res.iterations && again.effects.size() == res.effects.size(),
          "determinism: same request, same result");
    if (s && step_of(again, "reverb")) check(value(*step_of(again, "reverb"), "decay") == value(*s, "decay"), "determinism: same decay");

    // Leak caps (plan §5.1): -9 dB caps at Approximate, -5 dB is not reached
    // for a time-based effect, and the row says why without blaming the chain.
    RefxSearchRequest leaky = req;
    leaky.target.leak_db = -9.0;
    RefxSearchResult capped;
    check(run(rig, leaky, capped), "leak -9: runs");
    const RefxEffect* c = effect_of(capped, RefxKind::Reverb);
    check(c && (c->grade == RefxGrade::Approximate || c->grade == RefxGrade::NotReached), "leak -9: never better than Approximate");
    leaky.target.leak_db = -5.0;
    RefxSearchResult blocked;
    check(run(rig, leaky, blocked), "leak -5: runs");
    const RefxEffect* b = effect_of(blocked, RefxKind::Reverb);
    check(b && b->grade == RefxGrade::NotReached, "leak -5: a time-based effect is not reached");
    check(b && b->reason.find("other stems") != std::string::npos, "leak -5: the reason names the leakage");
    check(step_of(blocked, "reverb") == nullptr, "leak -5: no step is proposed");
    bool blames_chain = false;
    for (const auto& u : blocked.unreached)
        if (u.find("reverb") != std::string::npos || u.find("decay") != std::string::npos) blames_chain = true;
    check(!blames_chain, "leak -5: unreached does not blame the chain for the separation's fault");
}

void test_chorus_known() {
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, {RefxRole::Vocal, "chorus",
                             {{"delay", 12.0}, {"depth", 2.0}, {"rate", 0.8}, {"voices", 1.0}, {"spread", 0.0}, {"feedback", 0.0}, {"mix", 50.0}}},
                       refx::steady_noise(kRate, 31, 8.0), -40.0, req),
          "chorus: request builds");
    RefxSearchResult res;
    check(run(rig, req, res), "chorus: search runs");
    const RefxEffect* e = effect_of(res, RefxKind::Modulation);
    check(e != nullptr && e->method != RefxMethod::Net, "chorus: modulation row present");
    // The descriptors are blind and may not read a chorus off noise at all;
    // what must hold is that the row never overclaims.
    check(e && (e->grade != RefxGrade::NotReached) == (step_of(res, "chorus") != nullptr),
          "chorus: a step exists exactly when the row is reached");
}

void test_unreachable_is_honest() {
    Rig rig;
    RefxSearchRequest req;
    req.target = {RefxRole::Vocal, refx::steady_noise(kRate, 41, 3.0), -40.0, 1.0};
    RefxEffect e;
    e.kind = RefxKind::Modulation;
    e.grade = RefxGrade::Approximate;
    e.params = {{"delay_ms", 90.0}, {"depth_ms", 0.0}, {"rate_hz", 0.0}};
    req.warm_start.push_back(e);
    RefxSearchResult res;
    check(run(rig, req, res), "unreachable: search runs");
    const RefxEffect* r = effect_of(res, RefxKind::Modulation);
    check(r && r->grade == RefxGrade::NotReached, "unreachable: a 90 ms copy is beyond the chorus");
    check(!res.unreached.empty() && res.unreached[0].find("not reachable with the native chain") == 0,
          "unreachable: says what the chain lacks");
    check(step_of(res, "chorus") == nullptr, "unreachable: no step for a row not reached");
}

void test_mono_dry_cannot_widen() {
    Rig rig;
    RefxSearchRequest req;
    check(make_request(rig, {RefxRole::Vocal, "imager", {{"width_low", 150.0}, {"width_mid", 150.0}, {"width_high", 150.0}}},
                       refx::wide_noise(kRate, 51), -40.0, req),
          "mono dry: request builds");
    req.dry = refx::steady_noise(kRate, 52);  // the operator's track is mono
    RefxSearchResult res;
    check(run(rig, req, res), "mono dry: search runs");
    const RefxEffect* e = effect_of(res, RefxKind::Width);
    check(e && e->grade == RefxGrade::NotReached, "mono dry: the imager cannot widen it, Not reached");
    check(!res.unreached.empty(), "mono dry: unreached says so");
}

void test_budget_and_cancel() {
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
    check(!run(rig, req, none, 60, &stop, &why) && why == "cancelled", "cancel: stops with 'cancelled'");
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
