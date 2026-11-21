// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_searcher.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "cma_es.h"
#include "seat_region.h"

namespace sonora::analyze::vocalglue {
namespace {

struct Candidate {
    SeatPoint point{};
    VocalSeatFeatures features;
    std::vector<FeatureResidual> residuals;
    double cost = HUGE_VAL;
    bool valid = false;
};

// The level is the point of the pass; ducking is the one move that touches the whole bed, so its
// ceiling (2 dB, plan §1) weighs as a limit, not a preference.
double weight_of(const std::string& name) {
    if (name == "vocal_to_bed_lu") return 3.0;
    if (name == "ducking_db") return 4.0;
    return 1.0;
}

bool all_within(const std::vector<FeatureResidual>& r, double share) {
    for (const auto& x : r)
        if (!(x.distance <= share * x.tolerance)) return false;
    return !r.empty();
}

double rms_db(const std::vector<float>& x) {
    double s = 0.0;
    for (float v : x) s += double(v) * double(v);
    return 10.0 * std::log10(std::max(s / double(std::max<std::size_t>(x.size(), 1)), 1e-12));
}

// One signal set (the excerpt or the whole region), with what it takes to judge a point on it.
class Judge {
public:
    Judge(const SeatSpace& space, double rate, std::vector<float> vocal, BedSet bed, const SeatTarget& target,
          const VocalSeatTolerances& tol)
        : rate_(rate), vocal_(std::move(vocal)), bed_(std::move(bed)), target_(target), tol_(tol),
          eval_(space, rate) {}

    bool prepare(std::string& error) {
        bed_sum_ = bed_.sum();
        return meter_.prepare(rate_, vocal_, target_, error);
    }

    bool judge(const SeatPoint& p, Candidate& c, std::string& error) {
        SeatRender r;
        if (!eval_.render(p, vocal_, bed_, r, error)) return false;
        return score(p, r, c, error);
    }

    bool score(const SeatPoint& p, const SeatRender& r, Candidate& c, std::string& error) {
        SeatSignals s;
        s.vocal = &r.vocal;
        s.bed = &r.bed;
        s.returns = &r.returns;
        s.bed_unducked = r.bed_unducked.empty() ? nullptr : &r.bed_unducked;
        s.rt60_s = r.rt60_s;
        c = Candidate{};
        c.point = p;
        if (!meter_.measure(s, c.features, error)) return false;
        c.residuals = seat_residuals(c.features, tol_);
        c.cost = seat_cost(c.residuals);
        c.valid = true;
        return true;
    }

    // The starting point as it is: no chain, no send, the bed uncut.
    bool before(VocalSeatFeatures& f, std::string& error) {
        SeatSignals s;
        s.vocal = &vocal_;
        s.bed = &bed_sum_;
        return meter_.measure(s, f, error);
    }

    const SeatMeter& meter() const { return meter_; }
    const std::vector<float>& bed_sum() const { return bed_sum_; }
    SeatEvaluator& evaluator() { return eval_; }
    const std::vector<float>& vocal() const { return vocal_; }
    const BedSet& bed() const { return bed_; }

private:
    double rate_;
    std::vector<float> vocal_;
    BedSet bed_;
    std::vector<float> bed_sum_;
    const SeatTarget& target_;
    const VocalSeatTolerances& tol_;
    SeatEvaluator eval_;
    SeatMeter meter_;
};

// Moves the make-up so the level lands on the target: loudness is near-linear in gain.
bool calibrate_level(Judge& j, SeatPoint& seed, const VocalSeatTolerances& tol, int passes, int& evals,
                     std::string& error) {
    for (int k = 0; k < passes; ++k) {
        Candidate c;
        if (!j.judge(seed, c, error)) return false;
        ++evals;
        if (!c.features.vocal_to_bed_lu.valid) return true;
        const double delta = tol.vocal_to_bed_target_lu - c.features.vocal_to_bed_lu.value;
        seed[kDimLevel] = std::min(SeatSpace::hi(kDimLevel), std::max(SeatSpace::lo(kDimLevel), seed[kDimLevel] + delta));
        if (std::fabs(delta) < 0.25) break;
    }
    return true;
}

}  // namespace

double seat_cost(const std::vector<FeatureResidual>& residuals) {
    double cost = 0.0;
    for (const auto& r : residuals) {
        if (!std::isfinite(r.distance)) return HUGE_VAL;
        cost += weight_of(r.value) * r.distance / r.tolerance;
    }
    return cost;
}

bool CmaSeatSearcher::search(const SeatSearchRequest& request, SearchProgress& progress, SeatSearchResult& out,
                             std::string& error) {
    out = SeatSearchResult{};
    if (progress.cancelled()) {
        out.cancelled = true;
        return true;
    }
    if (request.vocal.samples.empty() || request.vocal.samples.size() != request.bed.samples.size() ||
        request.vocal.sample_rate != request.bed.sample_rate) {
        error = "seat: the vocal and the bed must be the same length and rate, and not empty";
        return false;
    }
    if (!seat_tolerances_valid(request.tolerances, error)) return false;
    const double rate = request.vocal.sample_rate;
    const int budget = std::max(request.budget, 1);

    BedSet bed = extras_.bed;
    if (bed.rest.empty()) {
        bed = BedSet{};
        bed.rest = request.bed.samples;
    } else if (bed.rest.size() != request.vocal.samples.size()) {
        error = "seat: the split bed is not the length of the vocal";
        return false;
    }

    // The whole region, judged once before and once after.
    SeatSpaceOptions so;
    so.cut_tracks = std::min<std::size_t>(bed.tracks.size(), kMaxBedCuts);
    so.ducking = extras_.ducking;
    so.duck_bus = extras_.duck_bus;
    so.bed_rms_db = rms_db(request.bed.samples);
    {
        SeatMeter probe;
        if (!probe.prepare(rate, request.vocal.samples, extras_.target, error)) return false;
        so.vocal_rms_db = probe.voiced_rms_db();
    }
    const SeatSpace space(so);
    Judge whole(space, rate, request.vocal.samples, bed, extras_.target, request.tolerances);
    if (!whole.prepare(error) || !whole.before(out.before, error)) return false;

    // The excerpt the search runs on.
    const std::size_t total = request.vocal.samples.size();
    const std::size_t want = static_cast<std::size_t>(kSeatExcerptSeconds * rate);
    std::size_t from = 0, len = total;
    if (total > want + static_cast<std::size_t>(2.0 * rate)) {
        from = densest_start(request.vocal.samples, rate, kSeatExcerptSeconds);
        len = std::min(want, total - from);
    }
    Judge part(space, rate, std::vector<float>(request.vocal.samples.begin() + static_cast<std::ptrdiff_t>(from),
                                                request.vocal.samples.begin() + static_cast<std::ptrdiff_t>(from + len)),
               bed.slice(from, len), extras_.target, request.tolerances);
    if (!part.prepare(error)) return false;

    int evals = 0;
    SeatPoint seed = space.seed();
    if (!calibrate_level(part, seed, request.tolerances, 2, evals, error)) return false;

    Candidate best;
    auto take = [&](const Candidate& c) {
        ++evals;
        if (!best.valid || c.cost < best.cost) best = c;
        progress.on_evaluation(evals, budget, best.cost, best.residuals);
    };
    {
        Candidate c;
        if (!part.judge(seed, c, error)) return false;
        take(c);
    }

    tonematch::CmaEs es(space.encode(seed), 0.2, kSearchPopulation, request.rng_seed);
    const std::vector<double> x0 = space.encode(seed);
    bool converged = all_within(best.residuals, kSeatConvergedShare);
    while (!converged && evals < budget && !progress.cancelled() && es.step_extent() > 1e-3) {
        const auto pop = es.ask();
        std::vector<double> costs(pop.size(), HUGE_VAL);
        for (std::size_t k = 0; k < pop.size() && evals < budget && !progress.cancelled(); ++k) {
            Candidate c;
            if (!part.judge(space.decode(pop[k], seed), c, error)) return false;
            // The pull toward the seed leaves the level free: it is meant to move.
            double pull = 0.0;
            const auto& act = space.active();
            for (std::size_t d = 0; d < act.size(); ++d)
                if (act[d] != kDimLevel) pull += (pop[k][d] - x0[d]) * (pop[k][d] - x0[d]);
            costs[k] = c.cost + kSeatSeedPull * pull / double(std::max<std::size_t>(act.size(), 1));
            c.cost = costs[k];
            take(c);
        }
        if (evals >= budget || progress.cancelled()) break;
        es.tell(costs);
        converged = all_within(best.residuals, kSeatConvergedShare);
    }
    out.cancelled = progress.cancelled();
    out.evaluations = evals;
    out.stopped_at_budget = !converged && evals >= budget;

    // The whole region through the best chain: the report's `after`, and what an A/B plays.
    SeatRender r;
    Candidate fin;
    if (!whole.evaluator().render(best.point, whole.vocal(), whole.bed(), r, error) ||
        !whole.score(best.point, r, fin, error))
        return false;
    out.after = fin.features;
    out.proposal.chain = space.chain(best.point);
    out.proposal.chain.residuals = fin.residuals;
    out.proposal.bed_cuts = space.cuts(best.point, bed.track_ids);
    best_render_ = std::move(r);
    best_point_ = best.point;
    return vocal_glue_proposal_valid(out.proposal, error);
}

}  // namespace sonora::analyze::vocalglue
