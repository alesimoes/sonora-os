// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX pipeline (ADR-0339 §3): separate the reference, measure
// each stem with classical descriptors, optionally warm-start from the
// inverse estimator (ADR-0340), then search OUR chain by analysis-by-
// synthesis and grade every effect. Every stage is an injected interface so
// the command, the planner and the UI run on fakes (`refx_fakes.h`).
// Offline only: it allocates and runs for seconds; never reached from a
// `process`.
#pragma once

#include <atomic>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/refx_report.h"
#include "sonora/analyze/separation.h"

namespace sonora::analyze {

// Plan §5.3 budget: 60 s and 400 renders per stem, a 10 s excerpt, a fixed seed.
constexpr double kRefxStemBudgetS = 60.0;
constexpr int kRefxStemRenders = 400;
constexpr double kRefxExcerptS = 10.0;
constexpr long long kRefxSeed = 0x5eed0339;

// Planar stereo; width, Haas and M/S descriptors need both channels.
struct RefxStereo {
    std::vector<float> left;
    std::vector<float> right;
    double sample_rate = 48000.0;
};

struct RefxStemAudio {
    RefxRole role = RefxRole::Other;
    RefxStereo audio;
    double leak_db = 0.0;
    double confidence = 1.0;
};

// One classical descriptor per effect kind (plan §5.2, one file each).
class RefxDescriptor {
public:
    virtual ~RefxDescriptor() = default;
    virtual RefxKind kind() const = 0;
    // Measures `stem`; method Dsp, grade Approximate until the search
    // grades it. False with `error` only on a real failure; "nothing to
    // measure" is a NotReached effect with its reason.
    virtual bool describe(const RefxStemAudio& stem, double tempo_bpm, RefxEffect& out, std::string& error) = 0;
};

// The inverse estimator's seam (ADR-0340). Absent or not installed is not an
// error: the pipeline stays classical and says so in the effect's reason.
class RefxEstimator {
public:
    virtual ~RefxEstimator() = default;
    virtual bool available() const = 0;
    // Effects with method Net, used as the search's warm start.
    virtual bool estimate(const RefxStemAudio& stem, std::vector<RefxEffect>& out, std::string& error) = 0;
};

// Renders a dry signal through steps of our processors, latency compensated,
// same length and rate as `dry` (ADR-0309 method b, stereo).
class RefxChainRenderer {
public:
    virtual ~RefxChainRenderer() = default;
    virtual bool render(const std::vector<RefxChainStep>& steps, const RefxStereo& dry, RefxStereo& out,
                        std::string& error) = 0;
};

// How much of the other stems each separated stem still holds, from the
// separation output alone (no ground truth). One entry per stem, in order.
struct RefxStemLeak {
    double leak_db = 0.0;     // <= 0; 0 = as loud as the stem itself
    double confidence = 1.0;  // 0..1, how clean the stem is
};

// Optional stage (ADR-0339 amendment, PR-1). Absent: the report keeps the
// placeholders (0 dB, 1.0) and says nothing about leakage.
class RefxLeakEstimator {
public:
    virtual ~RefxLeakEstimator() = default;
    virtual bool estimate(const SeparationOutput& sep, std::vector<RefxStemLeak>& out, std::string& error) = 0;
};

struct RefxSearchRequest {
    RefxStemAudio target;
    // The operator's dry track of this role, or empty: the searcher then uses
    // its role's neutral test signal (plan §5.3).
    RefxStereo dry;
    std::vector<RefxEffect> warm_start;  // descriptors, then estimator
    double tempo_bpm = 0.0;
    double budget_s = kRefxStemBudgetS;
    int max_renders = kRefxStemRenders;
    long long seed = kRefxSeed;
};

struct RefxSearchResult {
    std::vector<RefxChainStep> chain;
    std::vector<RefxEffect> effects;     // graded; method Search when refined
    std::vector<std::string> unreached;  // "not reachable with the native chain: missing X"
    double distance = 0.0;
    int iterations = 0;
    double time_s = 0.0;
};

// Analysis by synthesis (ADR-0309's CMA-ES core); bounded by `ai.mix_space`
// hard limits; deterministic for a given seed.
class RefxSearcher {
public:
    virtual ~RefxSearcher() = default;
    virtual bool search(const RefxSearchRequest& request, RefxChainRenderer& renderer,
                        const std::vector<RefxDescriptor*>& descriptors, const RunOptions& run,
                        RefxSearchResult& out, std::string& error) = 0;
};

struct RefxInput {
    SeparationInput audio;   // the reference, not owned
    std::string sha256;      // computed by the caller from the file bytes
    double tempo_bpm = 0.0;  // 0 = unknown
    std::vector<RefxRole> roles;  // empty = every stem the separator gives
    // Optional dry tracks per role, from the operator's session.
    std::vector<std::pair<RefxRole, RefxStereo>> dry;
    double budget_s = kRefxStemBudgetS;
    long long seed = kRefxSeed;
};

// Maps a separator's stem name to a role: the role's own name, plus the
// common four-stem name "vocals". Anything else is Other.
inline RefxRole refx_role_for_stem(const std::string& name) {
    RefxRole r = RefxRole::Other;
    if (name == "vocals") return RefxRole::Vocal;
    return parse_refx_role(name, r) ? r : RefxRole::Other;
}

// Composes the stages. Holds references to the injected stages; the
// estimator may be null (classical only).
class ReferenceFxAnalyzer {
public:
    ReferenceFxAnalyzer(SeparationBackend& separator, std::vector<RefxDescriptor*> descriptors,
                        RefxEstimator* estimator, RefxChainRenderer& renderer, RefxSearcher& searcher,
                        RefxLeakEstimator* leaks = nullptr)
        : separator_(separator),
          descriptors_(std::move(descriptors)),
          estimator_(estimator),
          renderer_(renderer),
          searcher_(searcher),
          leaks_(leaks) {}

    bool analyze(const RefxInput& in, const RunOptions& run, RefxReport& out, std::string& error);

private:
    bool wanted(const RefxInput& in, RefxRole role) const {
        if (in.roles.empty()) return true;
        for (RefxRole r : in.roles)
            if (r == role) return true;
        return false;
    }
    static RefxStereo planar(const SeparationOutput& sep, const SeparatedStem& s);
    bool cancelled(const RunOptions& run) const { return run.cancel && run.cancel->load(); }

    SeparationBackend& separator_;
    std::vector<RefxDescriptor*> descriptors_;
    RefxEstimator* estimator_;
    RefxChainRenderer& renderer_;
    RefxSearcher& searcher_;
    RefxLeakEstimator* leaks_;
};

inline RefxStereo ReferenceFxAnalyzer::planar(const SeparationOutput& sep, const SeparatedStem& s) {
    RefxStereo st;
    st.sample_rate = sep.sample_rate;
    const auto frames = static_cast<std::size_t>(sep.frames);
    const auto ch = static_cast<std::size_t>(sep.channels < 1 ? 1 : sep.channels);
    st.left.resize(frames);
    st.right.resize(frames);
    for (std::size_t i = 0; i < frames && (i + 1) * ch <= s.samples.size(); ++i) {
        st.left[i] = s.samples[i * ch];
        st.right[i] = s.samples[i * ch + (ch > 1 ? 1 : 0)];
    }
    return st;
}

inline bool ReferenceFxAnalyzer::analyze(const RefxInput& in, const RunOptions& run, RefxReport& out,
                                         std::string& error) {
    if (in.audio.frames <= 0 || in.audio.sample_rate <= 0.0 || in.audio.channels < 1) {
        error = "reference-fx: empty reference";
        return false;
    }
    SeparationOutput sep;
    if (!separator_.separate(in.audio, run, sep, error)) return false;
    RefxReport r;
    r.reference = {in.sha256, double(in.audio.frames) / in.audio.sample_rate, in.audio.sample_rate, in.tempo_bpm};
    r.separation.model = separator_.model_name();
    r.separation.non_commercial = separator_.non_commercial();
    r.search.seed = in.seed;
    std::vector<RefxStemLeak> leak;
    if (leaks_) {
        if (!leaks_->estimate(sep, leak, error)) return false;
        if (leak.size() != sep.stems.size()) {
            error = "reference-fx: the leak estimator did not return one entry per stem";
            return false;
        }
    }
    int searched = 0;
    for (std::size_t si = 0; si < sep.stems.size(); ++si) {
        const auto& s = sep.stems[si];
        if (cancelled(run)) {
            error = "cancelled";
            return false;
        }
        RefxStemAudio stem{refx_role_for_stem(s.name), planar(sep, s), leak.empty() ? 0.0 : leak[si].leak_db,
                           leak.empty() ? 1.0 : leak[si].confidence};
        r.separation.stems.push_back({s.name, stem.leak_db, stem.confidence});
        if (!wanted(in, stem.role)) continue;
        RefxSearchRequest req;
        req.tempo_bpm = in.tempo_bpm;
        req.budget_s = in.budget_s;
        req.seed = in.seed;
        for (RefxDescriptor* d : descriptors_) {
            RefxEffect e;
            if (!d->describe(stem, in.tempo_bpm, e, error)) return false;
            req.warm_start.push_back(std::move(e));
        }
        if (estimator_ && estimator_->available() && !estimator_->estimate(stem, req.warm_start, error)) return false;
        for (const auto& d : in.dry)
            if (d.first == stem.role) req.dry = d.second;
        req.target = std::move(stem);
        RefxSearchResult res;
        if (!searcher_.search(req, renderer_, descriptors_, run, res, error)) return false;
        r.stems.push_back({req.target.role, std::move(res.effects)});
        for (auto& c : res.chain) r.chain.push_back(std::move(c));
        for (auto& u : res.unreached) r.unreached.push_back(std::move(u));
        r.search.distance += res.distance;
        ++searched;
        r.search.iterations += res.iterations;
        r.search.time_s += res.time_s;
    }
    // The mean over the searched stems: a sum would grow with the stem count
    // and read as a worse match on a mix that merely has more stems.
    if (searched > 0) r.search.distance /= searched;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze
