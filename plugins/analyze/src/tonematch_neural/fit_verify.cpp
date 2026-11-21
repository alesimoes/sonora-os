// SPDX-License-Identifier: GPL-3.0-or-later
#include "fit_verify.h"

#include <algorithm>

#include "model_run.h"
#include "tiers.h"
#include "tone_audio.h"
#include "tone_extractor.h"
#include "tonematch_pipeline.h"

namespace sonora::analyze::neural {

bool prepare_verify_context(const InstrumentProfile& profile, const FeatureSet& reference, const MonoBuffer& di,
                            sonora::tonematch::Mode mode, const MonoBuffer* pair_dry, const MonoBuffer* pair_wet,
                            VerifyContext& out, std::string& error) {
    out.profile = &profile;
    out.reference = &reference;
    out.mode = mode;
    out.pair_dry = pair_dry;
    out.pair_wet = pair_wet;
    if (!tonematch::resample_mono(di, tonematch::kAnalysisRate, out.di48, error)) return false;
    // The baseline search scored this much of the DI; the network is scored on
    // the same stretch.
    const std::size_t keep = static_cast<std::size_t>(tonematch::kSearchDiSeconds * tonematch::kAnalysisRate);
    if (out.di48.samples.size() > keep) out.di48.samples.resize(keep);
    out.di_notes = tonematch::di_note_hint(out.di48);
    return true;
}

bool verify_model(const sonora::ampcab::NamModel& model, const VerifyContext& ctx, Verified& out, std::string& error) {
    MonoBuffer played;
    if (!run_nam(model, ctx.di48, played, error)) return false;
    tonematch::ToneFeatureExtractor extractor;
    extractor.set_note_hint(ctx.di_notes);
    Verified v;
    if (!extractor.extract(played, *ctx.profile, v.features, error)) return false;
    v.residuals = feature_residuals(*ctx.profile, *ctx.reference, v.features);
    v.score = normalised_score(*ctx.profile, v.residuals);
    if (ctx.mode == sonora::tonematch::Mode::Capture && ctx.pair_dry && ctx.pair_wet) {
        MonoBuffer wet_model;
        if (!run_nam(model, *ctx.pair_dry, wet_model, error)) return false;
        const std::size_t n = std::min(wet_model.samples.size(), ctx.pair_wet->samples.size());
        const std::size_t from = n - static_cast<std::size_t>(double(n) * kHoldoutFraction);
        const std::vector<float> x(wet_model.samples.begin() + static_cast<std::ptrdiff_t>(from),
                                   wet_model.samples.begin() + static_cast<std::ptrdiff_t>(n));
        const std::vector<float> y(ctx.pair_wet->samples.begin() + static_cast<std::ptrdiff_t>(from),
                                   ctx.pair_wet->samples.begin() + static_cast<std::ptrdiff_t>(n));
        v.has_esr = true;
        v.esr = gain_matched_esr(x, y);
    }
    out = std::move(v);
    return true;
}

}  // namespace sonora::analyze::neural
