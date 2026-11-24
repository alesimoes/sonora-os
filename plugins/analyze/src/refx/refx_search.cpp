// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_search.h"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <utility>

#include "refx_fit.h"
#include "refx_grades.h"
#include "refx_signal.h"

namespace sonora::analyze {

namespace {

using namespace refx;

// One effect per kind: the first measured one; a later one replaces it only
// when the first was not reached (the estimator's guess fills a gap the
// descriptor left, it does not double the row).
std::vector<RefxEffect> one_per_kind(const std::vector<RefxEffect>& in) {
    std::vector<RefxEffect> out;
    for (const RefxEffect& e : in) {
        auto it = std::find_if(out.begin(), out.end(), [&](const RefxEffect& o) { return o.kind == e.kind; });
        if (it == out.end())
            out.push_back(e);
        else if (it->grade == RefxGrade::NotReached && e.grade != RefxGrade::NotReached)
            *it = e;
    }
    return out;
}

const Term* worst_term(const std::vector<Term>& terms) {
    const Term* w = nullptr;
    for (const Term& t : terms)
        if (!w || t.distance > w->distance) w = &t;
    return w;
}

std::string number(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3g", v);
    return b;
}

std::string describe_gap(const std::vector<Term>& terms) {
    const Term* w = worst_term(terms);
    if (!w) return "the chain's render could not be measured";
    return "the widest gap is " + w->name + ": reference " + number(w->target) + ", our chain " + number(w->got) +
           " (" + number(w->distance) + " of the tolerance)";
}

RefxDescriptor* find_descriptor(const std::vector<RefxDescriptor*>& all, RefxKind kind) {
    for (RefxDescriptor* d : all)
        if (d && d->kind() == kind) return d;
    return nullptr;
}

struct Context {
    const RefxSearchRequest& req;
    RefxChainRenderer& renderer;
    const std::vector<RefxDescriptor*>& descriptors;
    const RunOptions& run;
    const RefxCmaSearcher::Options& opt;
    double t0 = 0.0;
    int slots = 1;
    int per_slot = 1;
};

RefxStereo source_for(const Context& c, const Slot& slot, std::size_t index) {
    if (!c.req.dry.left.empty() && c.req.dry.left.size() == c.req.dry.right.size())
        return loudest_excerpt(c.req.dry, kRefxExcerptS);
    return slot.neutral_source(c.req.target.audio.sample_rate, c.req.seed + 101 * (long long)(index + 1));
}

void finish_effect(const Context& c, const Slot& slot, const Fit& fit, RefxEffect& e, RefxSearchResult& out) {
    RefxGrade g = cap_for_leak(grade_for(fit.terms), e.kind, c.req.target.leak_db);
    const RefxGrade uncapped = grade_for(fit.terms);
    e.method = RefxMethod::Search;
    e.grade = g;
    e.reason = describe_gap(fit.terms);
    if (g != uncapped)
        e.reason += "; the grade is lowered because the separated stem still holds " + number(c.req.target.leak_db) +
                    " dB of the other stems";
    if (g == RefxGrade::NotReached) {
        // The leak cap is the separation's fault, not our chain's: the reason
        // says so, and `unreached` stays about what the chain lacks.
        if (uncapped != RefxGrade::NotReached) return;
        out.unreached.push_back(std::string("not reachable with the native chain: ") + slot.limit() + " (" +
                                describe_gap(fit.terms) + ")");
        return;
    }
    out.chain.push_back(step_for(slot, c.req.target.role, fit.values, false));
}

bool fit_effect(const Context& c, const Slot& slot, std::size_t index, RefxEffect& e, RefxSearchResult& out,
                std::vector<double>& costs, std::string& error) {
    RefxDescriptor* d = find_descriptor(c.descriptors, slot.kind());
    if (!d || e.grade == RefxGrade::NotReached) return true;  // nothing to fit: the measurement stands
    FitRequest fr;
    fr.slot = &slot;
    fr.role = c.req.target.role;
    fr.target = e;
    fr.source = source_for(c, slot, index);
    fr.tempo_bpm = c.req.tempo_bpm;
    fr.max_renders = c.per_slot;
    fr.seed = static_cast<std::uint64_t>(c.req.seed) + 7919u * (index + 1);
    if (c.opt.clock && c.req.budget_s > 0.0) {
        const double limit = c.t0 + c.req.budget_s;
        const auto& clock = c.opt.clock;
        fr.out_of_time = [clock, limit] { return clock() > limit; };
    }
    Fit fit;
    if (!fit_slot(fr, c.renderer, *d, c.run, fit, error)) return false;
    // A render the descriptors cannot read at all has no terms: Not reached,
    // never the measurement's own Approximate left standing.
    finish_effect(c, slot, fit, e, out);
    out.iterations += fit.renders;
    costs.push_back(fit.cost);
    return true;
}

}  // namespace

bool RefxCmaSearcher::search(const RefxSearchRequest& request, RefxChainRenderer& renderer,
                             const std::vector<RefxDescriptor*>& descriptors, const RunOptions& run,
                             RefxSearchResult& out, std::string& error) {
    if (request.target.audio.left.empty() || request.target.audio.left.size() != request.target.audio.right.size()) {
        error = "reference-fx: the stem to search has no audio or unequal channels";
        return false;
    }
    out = RefxSearchResult{};
    std::vector<RefxEffect> effects = one_per_kind(request.warm_start);
    const auto slots = make_slots();
    Context c{request, renderer, descriptors, run, opt_};
    c.t0 = opt_.clock ? opt_.clock() : 0.0;
    int used = 0;
    for (const auto& s : slots)
        for (const RefxEffect& e : effects)
            if (e.kind == s->kind() && e.grade != RefxGrade::NotReached && find_descriptor(descriptors, e.kind)) ++used;
    c.slots = std::max(used, 1);
    c.per_slot = std::max(1, std::min(request.max_renders, opt_.max_renders) / c.slots);

    std::vector<double> costs;
    std::size_t index = 0;
    // Chain order (slots), then the effects that have no slot, in their order.
    for (const auto& s : slots) {
        for (RefxEffect& e : effects) {
            if (e.kind != s->kind()) continue;
            if (run.cancel && run.cancel->load()) {
                error = "cancelled";
                return false;
            }
            if (!fit_effect(c, *s, index++, e, out, costs, error)) return false;
            if (run.progress) run.progress(double(index) / double(c.slots));
        }
    }
    for (RefxEffect& e : effects) out.effects.push_back(std::move(e));
    double sum = 0.0;
    for (double v : costs) sum += v;
    out.distance = costs.empty() ? 0.0 : sum / double(costs.size());
    out.time_s = opt_.clock ? opt_.clock() - c.t0 : 0.0;
    return true;
}

bool RefxCappedSearcher::search(const RefxSearchRequest& request, RefxChainRenderer& renderer,
                                const std::vector<RefxDescriptor*>& descriptors, const RunOptions& run,
                                RefxSearchResult& out, std::string& error) {
    if (!inner_.search(request, renderer, descriptors, run, out, error)) return false;
    for (RefxEffect& e : out.effects)
        if (e.grade == RefxGrade::Matched || e.grade == RefxGrade::Exact) {
            e.grade = RefxGrade::Approximate;
            e.reason += "; " + reason_;
        }
    return true;
}

}  // namespace sonora::analyze
