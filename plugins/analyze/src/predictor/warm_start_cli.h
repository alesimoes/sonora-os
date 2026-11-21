// SPDX-License-Identifier: GPL-3.0-or-later
//
// `--warm-start auto|off|<model>` (ADR-0310 §6) for the tone-match commands:
// parsing the flag and turning it into the predictor the pipeline asks.
//
//   off      the predictor is never built nor its manifest read: the search is
//            the one without the hook.
//   auto     (default) the manifest entry `param_predictor_<head>`, if any.
//   <model>  that manifest entry, by name.
//
// Whatever cannot be used becomes a predictor that fails with the reason, so
// the report line says why (`warm_start: none (<reason>)`) and the search runs
// unchanged: missing, corrupt, wrong layout, too big, too slow. Offline only.
#pragma once

#include <memory>
#include <string>

#include "manifest_args.h"
#include "param_predictor_ort.h"

namespace sonora::analyze {

struct WarmStartChoice {
    WarmStartMode mode = WarmStartMode::Auto;
    std::string model;  // empty with Auto: the head's own entry
};

// False for a value that is none of off, auto or a manifest-style name.
bool parse_warm_start_arg(const std::string& value, WarmStartChoice& out);

// A predictor that always says why it cannot predict.
class UnavailablePredictor final : public ParamPredictor {
public:
    explicit UnavailablePredictor(std::string reason) : reason_(std::move(reason)) {}
    bool predict(const PredictorInput&, WarmStart&, std::string& error) override {
        error = reason_;
        return false;
    }

private:
    std::string reason_;
};

// Null for off, or for a profile with no head (the pipeline reports that);
// otherwise a predictor, real or UnavailablePredictor. `paths` must already
// be resolved (resolve_manifest_args). The policy is cleared weights only.
std::unique_ptr<ParamPredictor> make_warm_start_predictor(const WarmStartChoice& choice,
                                                          const InstrumentProfile& profile,
                                                          const ChainProposal& base_seed, const ManifestArgs& paths,
                                                          RunnerFactory& factory);

// The directory of the running binary, for resolve_manifest_args.
std::string running_exe_directory();

}  // namespace sonora::analyze
