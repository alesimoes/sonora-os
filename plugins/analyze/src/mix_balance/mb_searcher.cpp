// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_searcher.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "mb_candidate.h"
#include "mb_extractor.h"
#include "mb_model.h"

namespace sonora::analyze::mixbalance {
namespace {

using Clock = std::chrono::steady_clock;

constexpr int kProgressBudget = 1000;
constexpr double kTrimStartDb = 0.25;   // a loudness change under this is left, the limit is 0.5 LU
constexpr double kMinGain = 0.05;       // a candidate must lower the summed residuals by this to be kept
constexpr int kRefineRounds = 2;
constexpr int kVerifyPasses = 4;
constexpr double kMaxTrimDb = 12.0;

double residual_cost(const std::vector<FeatureResidual>& r) {
    double c = 0.0;
    for (const auto& x : r) c += x.distance / x.tolerance;
    return c;
}

bool core_green(const std::vector<FeatureResidual>& r, const char* family) {
    for (const auto& x : r)
        if (x.family == family && x.verdict != Verdict::Green) return false;
    return true;
}

// The deepest drop of any multiband band's level between two renders of the
// bus, over the loud windows: the gain reduction the real compressor applied.
double real_gain_reduction_db(const MonoBuffer& without, const MonoBuffer& with) {
    Spectrogram a, b;
    if (!compute_spectrogram(without.samples, without.sample_rate, a) ||
        !compute_spectrogram(with.samples, with.sample_rate, b))
        return 0.0;
    const BandWindows wa = band_windows(a), wb = band_windows(b);
    const std::vector<char> use = gate_windows(wa.total);
    double worst = 0.0;
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t w = 0; w < wa.windows && w < wb.windows; ++w) {
            if (!use[w]) continue;
            const double la = db10(wa.e[w * kMixBands + 2 * i] + wa.e[w * kMixBands + 2 * i + 1]);
            const double lb = db10(wb.e[w * kMixBands + 2 * i] + wb.e[w * kMixBands + 2 * i + 1]);
            worst = std::max(worst, la - lb);
        }
    return worst;
}

std::vector<ErbGains> gains_of(const Candidate& c) {
    std::vector<ErbGains> gains(c.tracks.size());
    for (std::size_t i = 0; i < c.tracks.size(); ++i)
        if (c.tracks[i].eq.any()) gains[i] = eq_gain_at_erb_db(c.tracks[i].eq);
    return gains;
}

struct Verified {
    Candidate cand;
    MixFeatures after;
    std::vector<FeatureResidual> residuals;
    double cost = 0.0;
};

class Run {
public:
    Run(const MixSearchRequest& r, MixRenderer& rd, MixFeatureExtractor& ex, SearchProgress& pr)
        : req_(r), renderer_(rd), extractor_(ex), progress_(pr), deadline_(Clock::now() + budget(r)), rule_(rule_of(r)) {}

    bool go(MixSearchResult& out, std::string& error);

private:
    static MaskRule rule_of(const MixSearchRequest& r) {
        MaskRule m = r.masking;
        m.leader = r.leader;
        return m;
    }
    static Clock::duration budget(const MixSearchRequest& r) {
        return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(std::max(r.budget_seconds, 0.0)));
    }
    bool stop() {
        if (progress_.cancelled()) cancelled_ = true;
        if (Clock::now() >= deadline_) budget_hit_ = true;
        return cancelled_ || budget_hit_;
    }
    bool render_measure(const Candidate& c, MonoBuffer& bus, MixFeatures& f, std::string& error);
    bool verify(Candidate& c, Verified& v, std::string& error);
    bool adjust(Candidate& c, const MixFeatures& f, const MonoBuffer& bus, std::string& error);
    void bus_stages(StageContext& ctx, const MixModel& model, const std::vector<ErbGains>& gains, const MixBandArray& bias_spec,
                    const MixBandArray& bias_dyn, Candidate& c);
    void update_bias(const MixModel& model, const Candidate& c, const MixFeatures& after, MixBandArray& bias_spec,
                     MixBandArray& bias_dyn) const;
    void calibrate_offset(MixModel& model, const Candidate& c);
    bool probe_multiband(const MixModel& model, const Candidate& start, Verified& best, std::string& error);
    void note(const char* fmt, ...) const;
    void report(const Verified& best) { progress_.on_evaluation(evals_ + renders_, kProgressBudget, best.cost, best.residuals); }

    const MixSearchRequest& req_;
    MixRenderer& renderer_;
    MixFeatureExtractor& extractor_;
    SearchProgress& progress_;
    Clock::time_point deadline_;
    const MaskRule rule_;
    MixFeatures before_;
    int evals_ = 0;
    int renders_ = 0;
    bool cancelled_ = false;
    bool budget_hit_ = false;
    double real_gr_db_ = 0.0;  // the last real multiband reduction measured
    bool real_gr_valid_ = false;
    bool trace_ = std::getenv("SONORA_MIXBALANCE_TRACE") != nullptr;  // developer aid: decisions to stderr
};

void Run::note(const char* fmt, ...) const {
    if (!trace_) return;
    va_list ap;
    va_start(ap, fmt);
    std::fputs("mixbalance trace: ", stderr);
    std::vfprintf(stderr, fmt, ap);
    std::fputc('\n', stderr);
    va_end(ap);
}

// The model's detector offset that makes its deepest predicted reduction match
// the one the real multiband applied.
void Run::calibrate_offset(MixModel& model, const Candidate& c) {
    const BusBase base = model.base(gains_of(c));
    const ErbGains bus_gain = eq_gain_at_erb_db(c.bus_eq);
    double best_off = model.detector_offset(), best_err = 1e9;
    for (double off = 0.0; off <= 14.0; off += 0.5) {
        model.set_detector_offset(off);
        const Prediction p = model.predict(base, bus_gain, &c.bus_mb);
        double peak = 0.0;
        for (double g : p.peak_gr_db) peak = std::max(peak, g);
        if (std::fabs(peak - real_gr_db_) < best_err) {
            best_err = std::fabs(peak - real_gr_db_);
            best_off = off;
        }
    }
    model.set_detector_offset(best_off);
    note("detector offset %.1f dB (real reduction %.2f dB, model off by %.2f dB)", best_off, real_gr_db_, best_err);
}

bool Run::render_measure(const Candidate& c, MonoBuffer& bus, MixFeatures& f, std::string& error) {
    const MixBalanceProposal p = build_proposal(c, req_.tracks, req_.leader);
    std::vector<MonoBuffer> tracks;
    if (!renderer_.render(p, req_.tracks, tracks, bus, error)) return false;
    ++renders_;
    return extractor_.extract(req_.tracks, tracks, bus, f, error);
}

// True when it changed the candidate: the loudness trim, or the multiband
// backed off because its real reduction or the crest drop passed a limit.
bool Run::adjust(Candidate& c, const MixFeatures& f, const MonoBuffer& bus, std::string& error) {
    const double d = before_.integrated_lufs - f.integrated_lufs;
    if (std::fabs(d) > kTrimStartDb) {
        c.bus_eq.output_db = std::min(kMaxTrimDb, std::max(-kMaxTrimDb, c.bus_eq.output_db + d));
        round_eq(c.bus_eq);
        return true;
    }
    if (!c.bus_mb.any()) return false;
    Candidate plain = c;
    plain.bus_mb = MultibandSettings{};
    MonoBuffer without;
    MixBalanceProposal p = build_proposal(plain, req_.tracks, req_.leader);
    std::vector<MonoBuffer> tracks;
    if (!renderer_.render(p, req_.tracks, tracks, without, error)) return false;
    ++renders_;
    const double gr = real_gain_reduction_db(without, bus);
    real_gr_db_ = gr;
    real_gr_valid_ = true;
    const double drop = before_.crest_valid && f.crest_valid ? before_.crest_db - f.crest_db : 0.0;
    const double excess = std::max(gr / req_.limits.multiband_max_gr_db, drop / req_.tolerances.crest_max_reduction_db);
    note("real multiband reduction %.2f dB, crest drop %.2f dB, excess %.2f", gr, drop, excess);
    if (excess <= 1.0) return false;
    const double scale = 0.95 / excess;
    for (auto& b : c.bus_mb.band) b.ratio = 1.0 + (b.ratio - 1.0) * scale;
    round_multiband(c.bus_mb);
    for (auto& b : c.bus_mb.band)
        if (b.ratio < 1.15) b = BandComp{};
    return true;
}

bool Run::verify(Candidate& c, Verified& v, std::string& error) {
    MonoBuffer bus;
    MixFeatures f;
    for (int pass = 0;; ++pass) {
        if (!render_measure(c, bus, f, error)) return false;
        if (pass >= kVerifyPasses - 1) break;
        bool changed = adjust(c, f, bus, error);
        if (!error.empty()) return false;
        if (!changed) break;
    }
    v.cand = c;
    v.after = f;
    v.residuals = mix_residuals(req_.target, req_.tolerances, req_.leader, before_, f, &rule_);
    v.cost = residual_cost(v.residuals);
    note("verified: cost %.3f, bus eq %s, multiband %s, trim %.1f dB", v.cost, c.bus_eq.any() ? "yes" : "no",
         c.bus_mb.any() ? "yes" : "no", c.bus_eq.output_db);
    return true;
}

void Run::update_bias(const MixModel& model, const Candidate& c, const MixFeatures& after, MixBandArray& bias_spec,
                      MixBandArray& bias_dyn) const {
    const Prediction p = model.predict(model.base(gains_of(c)), eq_gain_at_erb_db(c.bus_eq), c.bus_mb.any() ? &c.bus_mb : nullptr);
    for (std::size_t b = 0; b < kMixBands; ++b) {
        if (p.spectrum.valid && after.bus_spectrum.valid) bias_spec[b] = after.bus_spectrum.db[b] - p.spectrum.db[b];
        if (p.dynamics.valid && after.bus_dynamics.valid) bias_dyn[b] = after.bus_dynamics.db[b] - p.dynamics.db[b];
    }
}

void Run::bus_stages(StageContext& ctx, const MixModel& model, const std::vector<ErbGains>& gains, const MixBandArray& bias_spec,
                     const MixBandArray& bias_dyn, Candidate& c) {
    const BusBase base = model.base(gains);
    c.bus_eq = EqSettings{};
    c.bus_mb = MultibandSettings{};
    EqSettings eq;
    if (run_bus_eq_stage(ctx, base, req_.target.curve.spectrum_db, bias_spec, eq)) c.bus_eq = eq;
    const ErbGains bus_gain = eq_gain_at_erb_db(c.bus_eq);
    MultibandSettings mb;
    if (!ctx.stop() && run_multiband_stage(ctx, base, bus_gain, req_.target, bias_spec, bias_dyn, mb)) c.bus_mb = mb;
}

// The surrogate has not brought the band dynamics in: try the multiband on the
// real render, ratio and threshold on a small grid around where the bands'
// levels lie, and keep what the render measures best. Each try is verified like
// any candidate (loudness trim, reduction and crest ceilings).
bool Run::probe_multiband(const MixModel& model, const Candidate& start, Verified& best, std::string& error) {
    std::array<bool, 4> active{};
    bool any = false;
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t b = 2 * i; b < 2 * i + 2; ++b)
            if (best.after.bus_dynamics.valid &&
                best.after.bus_dynamics.db[b] - req_.target.curve.dynamics_db[b] > 0.5 * req_.tolerances.dynamics_db) {
                active[i] = true;
                any = true;
            }
    if (!any) return true;
    Candidate base = start;
    base.bus_mb = MultibandSettings{};
    base.bus_eq.output_db = 0.0;
    const auto range = model.group_level_range(model.base(gains_of(base)), eq_gain_at_erb_db(base.bus_eq));
    for (double ratio : {2.5, 1.8})
        for (double shift : {-3.0, 0.0, 3.0}) {
            if (stop()) return true;
            Candidate c = base;
            for (std::size_t i = 0; i < 4; ++i)
                if (active[i]) c.bus_mb.band[i] = BandComp{range[i][0] + shift, ratio};
            round_multiband(c.bus_mb);
            Verified w;
            if (!verify(c, w, error)) return false;
            note("probe ratio %.1f, threshold at P10%+.0f dB: cost %.3f", ratio, shift, w.cost);
            if (w.cost + kMinGain < best.cost) best = w;
        }
    return true;
}

bool Run::go(MixSearchResult& out, std::string& error) {
    if (req_.tracks.empty()) {
        error = "mixbalance: no tracks";
        return false;
    }
    const std::size_t n = req_.tracks.size();
    Candidate none;
    none.tracks.assign(n, TrackPlan{});
    MonoBuffer bus0;
    if (!render_measure(none, bus0, before_, error)) return false;
    if (!before_.bus_spectrum.valid || !before_.bus_dynamics.valid) {
        error = "mixbalance: the mix is too short or too quiet to measure its balance";
        return false;
    }
    out = MixSearchResult{};
    out.before = before_;
    out.after = before_;

    Spectrogram bus_spec;
    MixModel model;
    if (!compute_spectrogram(bus0.samples, bus0.sample_rate, bus_spec) || !model.build(req_.tracks, bus_spec, error)) {
        if (error.empty()) error = "mixbalance: the mix cannot be analysed";
        return false;
    }
    Verified best;
    best.cand = none;
    best.after = before_;
    best.residuals = mix_residuals(req_.target, req_.tolerances, req_.leader, before_, before_, &rule_);
    best.cost = residual_cost(best.residuals);
    const double cost0 = best.cost;
    report(best);

    StageContext ctx{model, req_.tolerances, req_.limits, [this] { return stop(); }, req_.rng_seed, 0};
    MixBandArray bias_spec{}, bias_dyn{};
    std::vector<TrackPlan> plans(n);
    std::vector<ErbGains> gains(n);
    run_masking_stage(ctx, rule_, plans, gains);
    Candidate cand;
    cand.tracks = plans;
    if (!stop()) bus_stages(ctx, model, gains, bias_spec, bias_dyn, cand);
    evals_ = ctx.evals;
    note("first candidate: %zu tracks cut, bus eq %s, multiband %s", plans.size() - std::size_t(std::count_if(plans.begin(), plans.end(), [](const TrackPlan& t) { return !t.eq.any(); })),
         cand.bus_eq.any() ? "yes" : "no", cand.bus_mb.any() ? "yes" : "no");

    bool converged = false;
    if (!cand.empty() && !cancelled_) {
        Verified v;
        if (!verify(cand, v, error)) return false;
        if (v.cost + kMinGain < best.cost) best = v;
        report(best);
        Verified last = v;
        for (int round = 0; round < kRefineRounds && !stop(); ++round) {
            const bool masking_ok = core_green(last.residuals, "masking");
            if (masking_ok && core_green(last.residuals, "band_balance") && core_green(last.residuals, "band_dynamics")) {
                converged = true;
                break;
            }
            Candidate next = last.cand;
            std::vector<ErbGains> next_gains = gains_of(next);
            if (!masking_ok) {
                // A cell the render still shows contested: judge the cuts less
                // generously and choose them again.
                ctx.cut_margin = std::max(0.4, ctx.cut_margin - 0.2);
                std::vector<TrackPlan> again(n);
                next_gains.assign(n, ErbGains{});
                run_masking_stage(ctx, rule_, again, next_gains);
                next.tracks = again;
            }
            update_bias(model, last.cand, last.after, bias_spec, bias_dyn);
            if (real_gr_valid_ && last.cand.bus_mb.any()) calibrate_offset(model, last.cand);
            bus_stages(ctx, model, next_gains, bias_spec, bias_dyn, next);
            evals_ = ctx.evals;
            Verified w;
            if (!verify(next, w, error)) return false;
            const bool better = w.cost + kMinGain < best.cost;
            if (better) best = w;
            report(best);
            if (!better && round > 0) break;
            last = w;
        }
        if (!cancelled_ && !stop() && !core_green(best.residuals, "band_dynamics")) {
            if (!probe_multiband(model, best.cand.empty() ? last.cand : best.cand, best, error)) return false;
            report(best);
        }
    } else if (cand.empty()) {
        converged = true;  // nothing needed, or nothing helped
    }

    out.cancelled = cancelled_;
    out.stopped_at_budget = budget_hit_ && !converged && !cancelled_;
    out.evaluations = evals_ + renders_;
    const bool keep = !best.cand.empty() && best.cost + kMinGain < cost0;
    out.proposal = build_proposal(keep ? best.cand : none, req_.tracks, req_.leader);
    out.after = keep ? best.after : before_;
    out.proposal.residuals = keep ? best.residuals : mix_residuals(req_.target, req_.tolerances, req_.leader, before_, before_, &rule_);
    if (keep) out.proposal.diff = build_diff(best.cand, req_.tracks);
    // The report is JSON with float numbers: a verdict must not flip when a
    // distance on the edge of its band is rounded there.
    for (auto& r : out.proposal.residuals) {
        r.distance = static_cast<float>(r.distance);
        r.tolerance = static_cast<float>(r.tolerance);
        r.verdict = verdict_for(r.distance, r.tolerance);
    }
    return mix_proposal_valid(out.proposal, req_.limits, error);
}

}  // namespace

bool NativeMixBalanceSearcher::search(const MixSearchRequest& request, MixRenderer& renderer, MixFeatureExtractor& extractor,
                                      SearchProgress& progress, MixSearchResult& out, std::string& error) {
    error.clear();
    Run run(request, renderer, extractor, progress);
    return run.go(out, error);
}

}  // namespace sonora::analyze::mixbalance
