// SPDX-License-Identifier: GPL-3.0-or-later
#include "param_predictor_ort.h"

#include <chrono>
#include <cmath>
#include <cstdio>

#include "tone_searcher.h"

namespace sonora::analyze {
namespace {

double steady_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

// The static seed with every searched parameter set from the model's
// normalised answer. The same mapping the search uses (search_dims), so a
// row that two EQ instances share moves both, as the search would.
ChainProposal chain_from_prediction(const InstrumentProfile& profile, const ChainProposal& base,
                                    const std::vector<float>& answer) {
    ChainProposal c = base;
    c.residuals.clear();
    for (const auto& d : tonematch::search_dims(profile, base))
        for (std::size_t i = 0; i < profile.params.size(); ++i)
            if (profile.params[i].plugin_id == d.range.plugin_id && profile.params[i].param_id == d.range.param_id)
                c.steps[d.step].params[d.param].value = denormalise(profile.params[i], double(answer[i]));
    return c;
}

std::string ms_text(double ms) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", ms);
    return buf;
}

}  // namespace

OrtParamPredictor::OrtParamPredictor(std::unique_ptr<ModelRunner> runner, std::string model_id,
                                     InstrumentProfile profile, ChainProposal base_seed, ClockMs clock)
    : runner_(std::move(runner)),
      model_id_(std::move(model_id)),
      profile_(std::move(profile)),
      base_seed_(std::move(base_seed)),
      clock_(clock ? std::move(clock) : ClockMs(steady_ms)) {}

bool OrtParamPredictor::predict(const PredictorInput& input, WarmStart& out, std::string& error) {
    last_ms_ = -1.0;
    const std::vector<double> features = feature_vector(input.reference);
    Tensor in;
    in.name = "features";
    in.shape = {1, static_cast<std::int64_t>(features.size())};
    for (double x : features) in.data.push_back(static_cast<float>(x));

    // The first run pays the session's one-off setup; the figure reported
    // (and held to the limit) is a query as the next one would cost.
    std::vector<Tensor> result;
    if (!runner_->run({in}, result, error)) return false;
    const double t0 = clock_();
    if (!runner_->run({in}, result, error)) return false;
    last_ms_ = clock_() - t0;

    const std::size_t rows = profile_.params.size();
    if (result.size() != 1 || !tensor_consistent(result[0]) || result[0].data.size() != 2 * rows) {
        error = "model output is not " + std::to_string(2 * rows) + " values (" + std::to_string(rows) +
                " parameters and as many log-sigmas)";
        return false;
    }
    for (float v : result[0].data)
        if (!std::isfinite(v)) {
            error = "model output is not finite";
            return false;
        }
    if (last_ms_ > kMaxQueryMs) {
        error = "too slow (" + ms_text(last_ms_) + " ms, limit " + ms_text(kMaxQueryMs) + " ms)";
        return false;
    }

    const std::vector<float>& y = result[0].data;
    out.seed = chain_from_prediction(profile_, base_seed_, y);
    out.step_scale.clear();
    for (std::size_t i = 0; i < rows; ++i) out.step_scale.push_back(std::exp(double(y[rows + i])));
    out.model_id = model_id_;
    return true;
}

std::unique_ptr<OrtParamPredictor> load_param_predictor(const Manifest& manifest, std::string_view name,
                                                        const std::string& models_dir, const ModelPolicy& policy,
                                                        RunnerFactory& factory, const InstrumentProfile& profile,
                                                        const ChainProposal& base_seed, std::string& error,
                                                        OrtParamPredictor::ClockMs clock) {
    const ManifestEntry* e = find_model(manifest, name);
    if (!e) {
        error = "no model";
        return nullptr;
    }
    if (e->input.layout != kParamMlpLayout) {
        error = e->name + ": layout '" + e->input.layout + "' is not " + kParamMlpLayout;
        return nullptr;
    }
    if (e->size_bytes > kMaxParamModelBytes) {
        error = e->name + ": " + std::to_string(e->size_bytes) + " bytes is over the 1.5 MB limit";
        return nullptr;
    }
    FsFileDigest digest(kMaxParamModelBytes);
    std::unique_ptr<ModelRunner> runner = load_model(manifest, name, models_dir, policy, digest, factory, error);
    if (!runner) return nullptr;
    return std::make_unique<OrtParamPredictor>(std::move(runner), e->name + "/" + e->version, profile, base_seed,
                                               std::move(clock));
}

}  // namespace sonora::analyze
