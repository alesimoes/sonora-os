// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chain-parameter predictor seam (ADR-0310): a small model reads the
// reference's FeatureSet and proposes a starting chain for the tone search.
// It is a warm start only: the search still runs and still decides; a
// missing, failing or inconsistent prediction falls back to the static seed
// and the report says why (`warm_start: none (<reason>)`).
//
// The input is the FeatureSet the search already computes, so the feature
// registry is the model's input schema (training/predictor/schema.md);
// `feature_vector` and `normalise_param` are the one definition of the
// flattening and the parameter scale that the trainer mirrors.
// Offline only (sonora-analyze); allocates; never on the audio thread.
#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/analyze/warm_start.h"

namespace sonora::analyze {

// One trainer, one contract, a head per instrument group (ADR-0310 §1).
enum class PredictorHead { Guitar, Drums, Vocal };

inline const char* predictor_head_name(PredictorHead h) noexcept {
    switch (h) {
    case PredictorHead::Guitar: return "guitar";
    case PredictorHead::Drums: return "drums";
    case PredictorHead::Vocal: return "vocal";
    }
    return "guitar";
}

// The head for a tonematch / drumtone profile. Vocal Glue has no
// InstrumentProfile; its command names PredictorHead::Vocal itself. A class
// with no head returns false: no warm start, never a borrowed head.
inline bool head_for(const InstrumentProfile& profile, PredictorHead& out) noexcept {
    switch (profile.cls) {
    case InstrumentClass::Guitar: out = PredictorHead::Guitar; return true;
    case InstrumentClass::Kick:
    case InstrumentClass::Snare: out = PredictorHead::Drums; return true;
    }
    return false;
}

struct PredictorInput {
    PredictorHead head = PredictorHead::Guitar;
    FeatureSet reference;
};

class ParamPredictor {
public:
    virtual ~ParamPredictor() = default;
    // false with `error` when it cannot predict (no model for the head,
    // corrupt file, wrong input schema); `out` is then unspecified.
    virtual bool predict(const PredictorInput& input, WarmStart& out, std::string& error) = 0;
};

// `--warm-start auto|off` (ADR-0310 §4). Off never calls the predictor.
enum class WarmStartMode { Auto, Off };

// What the report's `warm_start` field says: a model id, or none and why.
struct WarmStartOutcome {
    bool used = false;
    std::string model_id;  // when used
    std::string reason;    // when not: "off", "no model", the predictor's error...
};

inline std::string warm_start_line(const WarmStartOutcome& o) {
    return o.used ? "warm_start: model " + o.model_id : "warm_start: none (" + o.reason + ")";
}

// A prediction is trusted only if it is a chain this profile may hold and
// its steps are finite and inside [0, 1]: a model that disagrees with the
// profile is dropped, not clamped.
inline bool warm_start_valid(const WarmStart& w, const InstrumentProfile& profile, std::string& error) {
    if (w.model_id.empty()) {
        error = "prediction carries no model id";
        return false;
    }
    if (!proposal_valid(w.seed, profile.chain_template, error)) return false;
    if (!w.step_scale.empty() && w.step_scale.size() != profile.params.size()) {
        error = "step_scale has " + std::to_string(w.step_scale.size()) + " entries, profile has " +
                std::to_string(profile.params.size()) + " parameters";
        return false;
    }
    for (double s : w.step_scale)
        if (!std::isfinite(s) || !(s > 0.0) || s > 1.0) {
            error = "step_scale outside (0, 1]";
            return false;
        }
    for (const auto& step : w.seed.steps)
        for (const auto& p : step.params)
            if (!std::isfinite(p.value)) {
                error = "non-finite parameter " + step.plugin_id + "." + p.id;
                return false;
            }
    return true;
}

// The one place a command asks for a warm start. Returns the value to put
// in `SearchRequest::warm_start`: nullopt on off, no head, no predictor,
// a failed or an invalid prediction, so every fallback is the plain search.
inline std::optional<WarmStart> resolve_warm_start(WarmStartMode mode, ParamPredictor* predictor,
                                                   const InstrumentProfile& profile, const FeatureSet& reference,
                                                   WarmStartOutcome& outcome) {
    outcome = WarmStartOutcome{};
    if (mode == WarmStartMode::Off) {
        outcome.reason = "off";
        return std::nullopt;
    }
    PredictorInput in;
    if (!head_for(profile, in.head)) {
        outcome.reason = "no head for this instrument";
        return std::nullopt;
    }
    if (!predictor) {
        outcome.reason = "no model";
        return std::nullopt;
    }
    in.reference = reference;
    WarmStart w;
    std::string error;
    if (!predictor->predict(in, w, error)) {
        outcome.reason = error.empty() ? "prediction failed" : error;
        return std::nullopt;
    }
    if (!warm_start_valid(w, profile, error)) {
        outcome.reason = "invalid prediction: " + error;
        return std::nullopt;
    }
    outcome.used = true;
    outcome.model_id = w.model_id;
    return w;
}

// ---- shared with the trainer (training/predictor/schema.md) -------------

// Families in set order, values in spec order; each value contributes its
// numbers (0 when invalid) then a validity flag (1 or 0).
inline std::vector<double> feature_vector(const FeatureSet& s) {
    std::vector<double> v;
    for (const auto& f : s.families)
        for (const auto& fv : f.values) {
            for (double x : fv.values) v.push_back(fv.valid && std::isfinite(x) ? x : 0.0);
            v.push_back(fv.valid ? 1.0 : 0.0);
        }
    return v;
}

// The inverse of `denormalise` (instrument_profile.h), clamped to [0, 1].
inline double normalise_param(const SearchParam& p, double v) {
    double u = 0.0;
    if (p.log)
        u = (v > 0.0 && p.min > 0.0 && p.max > p.min) ? std::log(v / p.min) / std::log(p.max / p.min) : 0.0;
    else
        u = p.max > p.min ? (v - p.min) / (p.max - p.min) : 0.0;
    return u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
}

}  // namespace sonora::analyze
