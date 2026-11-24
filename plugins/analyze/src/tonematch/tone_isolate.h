// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar isolation for a reference taken from a mix (ADR-0309 §1, ADR-0165):
// - none: the region as it is;
// - hpss: the harmonic stem of the median-filter split (common/stems),
//   local, no model, no network. It keeps sustained tones and drops drum hits;
//   it does not remove a bass or a keyboard, which the report's
//   residuals then show;
// - ml: the "Other" stem of the model separator, only when one is installed
//   (SONORA_STEMS_MODEL and a manifest that passes the allow-list; ADR-0284).
//   Never a silent fallback to hpss (ADR-0066): without a model it fails
//   with "ml stem model not installed". This is the one seam a later model
//   (a guitar stem, ai.neural_models) plugs into; nothing else here knows.
// Offline only; allocates.
#pragma once

#include <string>

#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/tonematch_report.h"

namespace sonora::stems {
enum class StemKind;  // common/stems; kept out of this header
}

namespace sonora::analyze::tonematch {

constexpr const char* kMlNotInstalled = "ml stem model not installed";

// True when the ml mode can run; else `reason` starts with kMlNotInstalled.
bool ml_isolation_available(std::string& reason);

// One seam for every class: the local (HPSS) stem and the model stem to take.
// The drum pass takes Percussive and Drums (ADR-0325 §2).
bool isolate_stem(const MonoBuffer& region, IsolateMode mode, sonora::stems::StemKind local_kind,
                  sonora::stems::StemKind model_kind, MonoBuffer& out, std::string& error);

// The percussive stem (HPSS) or the drums stem of a model separator: the
// drum pass's first step on a mix (ADR-0325 §2). HPSS caps the tier.
bool isolate_drums(const MonoBuffer& region, IsolateMode mode, MonoBuffer& out, std::string& error);

bool isolate_guitar(const MonoBuffer& region, IsolateMode mode, MonoBuffer& out, std::string& error);

}  // namespace sonora::analyze::tonematch
