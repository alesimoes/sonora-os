// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kinds of file "<session>/assets/tonematch/" holds (ADR-0323 §2,
// ADR-0325 §2, plan ai.tone_match_drums_neural slice D2b). Guitar and drum
// Tone Match share the folder; every kind but the card is named after the
// SHA-256 of its own bytes:
//
//   <sha256>.nam          a Timbre model (guitar or drum)
//   <sha256>.card.json    its card, named after the model it describes
//   <sha256>.voice.json   a drum Voice's synth parameters (reserved: copied
//                         and checked, played by nothing until D4)
//   <sha256>.wav          that Voice's one-shot render
//
// Names, references and the card's licence reading, with no JSON parser and
// no plugin dependency: engine/control cannot depend on a plugin.
// Control-thread and saver-thread code: allocates, never throws.
#pragma once

#include <set>
#include <string>
#include <string_view>

namespace sonora::session_files {

enum class ToneMatchAssetKind { Model, Card, Voice, VoiceRender };

// Whether `name` is "<64 lower-case hex><suffix of a kind>"; `kind` and
// `sha` get what it is.
bool tonematch_asset_kind(std::string_view name, ToneMatchAssetKind* kind = nullptr, std::string* sha = nullptr);

// ".nam", ".card.json", ".voice.json", ".wav".
std::string_view tonematch_asset_suffix(ToneMatchAssetKind kind);

// Every kind but the card is content-addressed by its own bytes: copies and
// checks hash it against its name.
inline bool tonematch_asset_hashed(ToneMatchAssetKind kind) { return kind != ToneMatchAssetKind::Card; }

// The file names ("<sha>.nam", "<sha>.voice.json", "<sha>.wav") a plugin
// state's bytes name by their session path "assets/tonematch/<name>",
// relative or inside an absolute path. A state never names a card.
std::set<std::string> tonematch_referenced_files(std::string_view state_bytes);

// Whether a card's text marks its model non-commercial: no `licence_label`
// or one other than "distributable" (unclear means excluded, ADR-0011
// §4.6), or a drum separator whose licence is non-commercial or unclear
// (ADR-0325 §4: NC from any separator propagates, even past a hand-edited
// label).
bool tonematch_card_non_commercial(const std::string& card_text);

}  // namespace sonora::session_files
