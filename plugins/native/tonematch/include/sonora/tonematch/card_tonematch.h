// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's `tonematch` block (ADR-0323 §4). A fitted Tone Match model's
// sidecar `<sha256>.card.json` carries the ADR-0069 card fields, the
// ADR-0321 `training` block (pipeline, config hash, datasets with licences,
// seed, metric, weights' use; read and policed by sonora/ampcab), and this
// block: what the fit was matched to and how well.
//
//   "tonematch": {
//     "mode": "capture" | "isolated" | "mix",
//     "reference_sha256": "...",      // never the file name, never the audio
//     "di_take_id": "...",            // the owner's DI take in the session
//     "region": {"start_s": 12.0, "end_s": 32.0},
//     "base_model_id": "...",         // base library model it started from
//     "separator_id": "...", "separator_licence": "...",   // mode mix only
//     "baseline_score": 0.41,         // ADR-0309 chain, lower is better
//     "scores": {"esr": 0.015, "spectrum_db": 0.4, ...},
//     "tier": "exact" | "matched" | "approximate" | "not_reached",
//     "eco_variant_sha256": "...",    // optional
//     "licence_label": "distributable" | "personal_non_commercial"
//   }
//
// Control-thread code: allocates, never on an audio thread, never throws.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/json/json.h"

namespace sonora::tonematch {

// The three reference cases of ADR-0324 §1.
enum class Mode { Capture, Isolated, Mix };
// ADR-0324 §4: the tier reached. A case's ceiling: capture -> exact,
// isolated -> matched, mix -> approximate.
enum class Tier { Exact, Matched, Approximate, NotReached };
// Mirrors ADR-0321 WeightsUse: NC as soon as any input weight, dataset or
// separator is NC; the session that holds it is then marked NC too.
enum class LicenceLabel { Distributable, PersonalNonCommercial };

const char* mode_name(Mode m) noexcept;
bool parse_mode(std::string_view s, Mode& out) noexcept;
const char* tier_name(Tier t) noexcept;
bool parse_tier(std::string_view s, Tier& out) noexcept;
const char* licence_label_name(LicenceLabel l) noexcept;
bool parse_licence_label(std::string_view s, LicenceLabel& out) noexcept;

// The best tier a mode can claim (the window never shows a better word than
// the measurement, nor than the case allows).
Tier ceiling(Mode m) noexcept;
// Whether `t` is at most `c` (Exact > Matched > Approximate > NotReached).
bool tier_within(Tier t, Tier c) noexcept;

constexpr float kRegionMinS = 5.0f;
constexpr float kRegionMaxS = 30.0f;

struct TonematchBlock {
    Mode mode = Mode::Isolated;
    std::string reference_sha256;
    std::string di_take_id;
    float region_start_s = 0.0f;
    float region_end_s = 0.0f;
    std::string base_model_id;
    std::string separator_id;       // mode mix only
    std::string separator_licence;  // SPDX-like, with separator_id
    float baseline_score = 0.0f;  // floats: exact JSON round trip
    std::vector<std::pair<std::string, float>> scores;  // file order
    Tier tier = Tier::NotReached;
    std::string eco_variant_sha256;
    LicenceLabel licence_label = LicenceLabel::Distributable;
};

// Shape: missing, mistyped and unknown fields, unknown enum values.
std::vector<std::string> read_tonematch(const json::Value& v, TonematchBlock& out);
// Policy: hashes, region length, tier within the mode's ceiling, separator
// only in mix mode, NC propagation from the separator's licence.
std::vector<std::string> validate_tonematch(const TonematchBlock& b);
json::Value tonematch_value(const TonematchBlock& b);

bool operator==(const TonematchBlock& a, const TonematchBlock& b);

}  // namespace sonora::tonematch
