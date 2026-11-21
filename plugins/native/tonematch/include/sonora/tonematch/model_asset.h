// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match model asset (ADR-0323 §1-§2): a fitted `.nam` file stored
// in the session, content-addressed by its sha256, with a sidecar card and
// an optional eco variant. The plugin state carries only the sha256 and the
// session-relative path; the file is the truth and is never re-trained on
// load (ADR-0321 reproducibility).
//
//   <session>/assets/tonematch/<sha256>.nam
//   <session>/assets/tonematch/<sha256>.card.json
//
// Control-thread code: allocates, never on an audio thread.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace sonora::tonematch {

// The session-relative directory of every Tone Match asset.
constexpr const char* kAssetDir = "assets/tonematch";

// The two architectures the shipped kernels run (ADR-0323 §1). "Standard"
// and stacked models are never produced: they miss class E.
enum class Architecture { WaveNetFeather, Lstm };

const char* architecture_name(Architecture a) noexcept;
bool parse_architecture(std::string_view s, Architecture& out) noexcept;

// 64 lower-case hex characters.
bool is_sha256(std::string_view s) noexcept;

// "assets/tonematch/<sha>.nam" and its card; empty when `sha` is not a sha256.
std::string model_relative_path(std::string_view sha);
std::string card_relative_path(std::string_view sha);

struct ToneModelAsset {
    std::string sha256;              // of the .nam file's bytes
    std::string relative_path;       // model_relative_path(sha256)
    Architecture architecture = Architecture::WaveNetFeather;
    std::string eco_sha256;          // empty when there is no eco variant
    std::string eco_relative_path;   // model_relative_path(eco_sha256) or empty
};

// Refusals, never throws: a sha that is not hex, a path that is not the
// content address (so a hostile state cannot point outside
// assets/tonematch), an eco variant equal to the model.
std::vector<std::string> validate_asset(const ToneModelAsset& a);

bool operator==(const ToneModelAsset& a, const ToneModelAsset& b);
inline bool operator!=(const ToneModelAsset& a, const ToneModelAsset& b) { return !(a == b); }

}  // namespace sonora::tonematch
