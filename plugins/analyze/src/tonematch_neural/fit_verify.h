// SPDX-License-Identifier: GPL-3.0-or-later
//
// Verifying a fitted model (ADR-0324 §2 step 5): the exported `.nam` is run
// through the shipped C++ kernels on the operator's DI and measured with the
// same features and the same score as the baseline chain, so "the network
// beats the chain" compares like with like. In capture mode the held-out
// part of the pair also gives the error-to-signal ratio. Offline only.
#pragma once

#include <string>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/tonematch/card_tonematch.h"
#include "tone_notes.h"

namespace sonora::analyze::neural {

constexpr double kHoldoutFraction = 0.2;

struct VerifyContext {
    const InstrumentProfile* profile = nullptr;
    const FeatureSet* reference = nullptr;  // of the reference region
    MonoBuffer di48;                        // the DI the baseline chain was scored on (<= 12 s)
    std::vector<tonematch::NoteSpan> di_notes;
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;
    const MonoBuffer* pair_dry = nullptr;   // capture only, 48 kHz
    const MonoBuffer* pair_wet = nullptr;   // capture only, 48 kHz, same length
};

struct Verified {
    FeatureSet features;
    std::vector<FeatureResidual> residuals;
    double score = 0.0;
    bool has_esr = false;
    double esr = 0.0;
};

// The DI of the baseline's scoring: at most kSearchDiSeconds, 48 kHz.
bool prepare_verify_context(const InstrumentProfile& profile, const FeatureSet& reference, const MonoBuffer& di,
                            sonora::tonematch::Mode mode, const MonoBuffer* pair_dry, const MonoBuffer* pair_wet,
                            VerifyContext& out, std::string& error);

bool verify_model(const sonora::ampcab::NamModel& model, const VerifyContext& ctx, Verified& out, std::string& error);

}  // namespace sonora::analyze::neural
