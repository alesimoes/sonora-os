// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_searcher.h"

#include <algorithm>
#include <array>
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
    if (name == "sibilance_db") return 2.0;  // a harshness ceiling: it is the first thing a listener hears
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

    bool tonal_deviation(std::array<double, kThirdBands>& dev) { return meter_.tonal_deviation(vocal_, dev); }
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

// The presence bell on the band the long-term spectrum is furthest from the
// target in, when that band is in the bell's range and over 1 dB off: one
// measurement says what 22 dimensions of CMA-ES would take a quick budget to
// find. 0.8 of the deviation, so the search refines rather than undoes.
void seed_tone(Judge& j, SeatPoint& seed) {
    std::array<double, kThirdBands> dev{};
    if (!j.tonal_deviation(dev)) return;
    int pick = -1;
    for (int b = 0; b < kThirdBands; ++b) {
        const double hz = BandAnalyzer::third_centre_hz(b);
        if (hz < SeatSpace::lo(kDimPresFreq) || hz > SeatSpace::hi(kDimPresFreq)) continue;
        const double d = std::fabs(dev[std::size_t(b)]);
        if (d > 1.0 && (pick < 0 || d > std::fabs(dev[std::size_t(pick)]))) pick = b;
    }
    if (pick < 0) return;
    seed[kDimPresFreq] = BandAnalyzer::third_centre_hz(pick);
    seed[kDimPresGain] = std::min(SeatSpace::hi(kDimPresGain), std::max(SeatSpace::lo(kDimPresGain), -0.8 * dev[std::size_t(pick)]));
}

// The masking row's margin: the plain cost is zero anywhere under the ceiling,
// so CMA-ES stops caring at 3.97 dB of 4 and a small change elsewhere (another
// renderer, another build) tips it over. The refinement below also pays for
// the last fifth of the ceiling.
constexpr double kMaskingMarginShare = 0.8;

double refined_cost(const Candidate& c, double masking_tol) {
    double cost = seat_cost(c.residuals);
    if (c.features.masking_loss_db.valid)
        cost += std::max(0.0, c.features.masking_loss_db.value - kMaskingMarginShare * masking_tol) / masking_tol;
    return cost;
}

bool masking_open(const Candidate& c, double masking_tol) {
    return c.features.masking_loss_db.valid && c.features.masking_loss_db.value > kMaskingMarginShare * masking_tol;
}

// A deterministic pattern search over the bells and the shelf that move the
// 1-5 kHz partial loudness (and the level, free inside its +-1 LU), from the best point: each dimension a step up,
// else a step down, kept when the refined cost falls; the steps halve each round.
bool refine_masking(Judge& j, Candidate& best, double masking_tol, int limit, int& evals, SearchProgress& progress,
                    std::string& error) {
    struct Move {
        int dim;
        double step;
        bool log;
    };
    Move moves[] = {{kDimLevel, 1.0, false}, {kDimPresGain, 1.5, false}, {kDimAirGain, 1.5, false}, {kDimPresFreq, 0.2, true}, {kDimLowGain, 1.0, false}};
    Candidate cur = best;
    double cur_cost = refined_cost(cur, masking_tol);
    for (int round = 0; round < 4; ++round) {
        for (const Move& m : moves) {
            for (int sign : {1, -1}) {
                if (evals >= limit || progress.cancelled()) goto done;
                SeatPoint pt = cur.point;
                const double lo = SeatSpace::lo(m.dim), hi = SeatSpace::hi(m.dim);
                const double v = m.log ? pt[std::size_t(m.dim)] * std::exp(sign * m.step) : pt[std::size_t(m.dim)] + sign * m.step;
                pt[std::size_t(m.dim)] = std::min(hi, std::max(lo, v));
                if (pt == cur.point) continue;
                Candidate t;
                if (!j.judge(pt, t, error)) return false;
                ++evals;
                const double tc = refined_cost(t, masking_tol);
                progress.on_evaluation(evals, limit, std::min(tc, cur_cost), t.residuals);
                if (tc < cur_cost) {
                    cur = t;
                    cur_cost = tc;
                    break;
                }
            }
        }
        for (Move& m : moves) m.step *= 0.5;
    }
done:
    if (cur_cost < refined_cost(best, masking_tol)) {
        cur.cost = seat_cost(cur.residuals);
        best = cur;
    }
    return true;
}

bool over_tolerance(const std::vector<FeatureResidual>& r, const char* value) {
    for (const auto& x : r)
        if (x.value == value) return x.distance > 0.0;
    return false;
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
    // The tone seed goes in before the level is calibrated: a presence lift is
    // louder, and the calibration absorbs it.
    seed_tone(part, seed);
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
        // Sibilance is one dimension's job (the de-esser's threshold): a short
        // sweep from firm to gentle finds where it turns green, which a 22-D
        // random search finds only by luck in a quick budget. The threshold is
        // re the voice's whole-band RMS and the detector hears one band, so a
        // burst sits far below it.
        if (over_tolerance(c.residuals, "sibilance_db")) {
            const double thresholds[] = {-30.0, -24.0, -20.0, -16.0, -13.0, -10.0, -7.0, -4.0};
            SeatPoint best_pt = seed;
            double best_cost = c.cost;
            for (double thr : thresholds) {
                if (evals >= budget) break;
                SeatPoint pt = seed;
                pt[kDimDeessThr] = thr;
                Candidate t;
                if (!part.judge(pt, t, error)) return false;
                take(t);
                if (t.cost < best_cost) {
                    best_cost = t.cost;
                    best_pt = pt;
                }
            }
            seed = best_pt;
        }
    }

    tonematch::CmaEs es(space.encode(seed), 0.2, kSearchPopulation, request.rng_seed);
    const std::vector<double> x0 = space.encode(seed);
    bool converged = all_within(best.residuals, kSeatConvergedShare);
    // When masking is open at the start, the last evaluations are kept for the
    // refinement (at most 16, a quarter of the budget).
    const double masking_tol = request.tolerances.masking_loss_max_db;
    const int reserve = masking_open(best, masking_tol) ? std::min(16, budget / 4) : 0;
    const int cma_limit = budget - reserve;
    while (!converged && evals < cma_limit && !progress.cancelled() && es.step_extent() > 1e-3) {
        const auto pop = es.ask();
        std::vector<double> costs(pop.size(), HUGE_VAL);
        for (std::size_t k = 0; k < pop.size() && evals < cma_limit && !progress.cancelled(); ++k) {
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
        if (evals >= cma_limit || progress.cancelled()) break;
        es.tell(costs);
        converged = all_within(best.residuals, kSeatConvergedShare);
    }
    if (reserve > 0 && !progress.cancelled() && !refine_masking(part, best, masking_tol, budget, evals, progress, error))
        return false;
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
