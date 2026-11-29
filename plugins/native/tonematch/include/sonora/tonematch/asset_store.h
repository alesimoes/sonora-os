// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match asset in the session folder (ADR-0323 §2, plan
// ai.tone_match_neural §3.2): a fitted `.nam` and its card, written once
// under their content address and read back with the bytes checked
// against the name.
//
//   <session>/assets/tonematch/<sha256>.nam
//   <session>/assets/tonematch/<sha256>.card.json
//
// Content-addressed: a file whose sha is already there is never
// rewritten. A file is written to a temporary name beside it and renamed,
// so a crash leaves either nothing or the whole file. The session's
// Save As / backup copy `assets/` with the audio (the session half, plan
// §4); this is the plugin half: import, resolve, read, licence.
//
// Control-thread code: file I/O and allocation, never on an audio thread,
// never throws.
#pragma once

#include <string>
#include <string_view>

#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::ampcab {
struct NamModel;
}

namespace sonora::tonematch {

// What a fit hands the session: the model's bytes, its card's text (an
// object with a "tonematch" block, card_tonematch.h), and optionally the
// eco variant's bytes.
struct ImportRequest {
    std::string_view nam;
    std::string_view card;
    std::string_view eco_nam;  // empty when there is none
};

// Validates (the `.nam` reader must accept both files, the card's block
// must pass validate_tonematch, its eco_variant_sha256 must name the eco
// file given), then writes what is not already there. `out` is the asset
// the plugin state carries. False with *error (one sentence) otherwise;
// nothing is written then.
bool import_asset(const std::string& session_dir, const ImportRequest& req, ToneModelAsset& out,
                  std::string* error);

// The absolute path of a session-relative asset path.
std::string resolve(const std::string& session_dir, const std::string& relative_path);

// Reads a `.nam` and refuses it unless sha256(bytes) == `sha` (a corrupt
// or replaced file is caught here, not heard) and the reader accepts it.
bool read_model(const std::string& path, std::string_view sha, ampcab::NamModel& out, std::string* error);

// Reads both files of an asset (the eco one when the asset names one).
// `has_eco` says whether `eco` was filled.
bool read_asset(const std::string& session_dir, const ToneModelAsset& asset, ampcab::NamModel& model,
                ampcab::NamModel& eco, bool& has_eco, std::string* error);

// From an absolute `<dir>/<sha>.nam`: the asset, its eco variant taken
// from the card beside it (no card: no eco). False when the name is not a
// content address.
bool asset_from_path(const std::string& nam_path, ToneModelAsset& out, std::string* error);

// Where the card and the eco variant of the model at `nam_path` are. In a
// session's "assets/tonematch" they sit beside it. A plugin state saved by a
// host does not keep them together (Sonora's "Plugin Files/<sha256>/" holds
// one file per folder), so the plugin names them in slots of their own and
// passes those paths here as hints. A hint is taken only under the name the
// model gives its card ("<model sha>.card.json") and the card gives its eco
// variant ("<eco sha>.nam"): a file left over from another model is never
// used. Empty strings for what is not found; `nam_path` needs no file.
struct AssetFiles {
    std::string card_path;
    std::string eco_path;
    std::string eco_sha256;
};
AssetFiles asset_files(const std::string& nam_path, const std::string& card_hint, const std::string& eco_hint);

// The card's licence label. Unclear means excluded (ADR-0011 §4.6): a
// missing, unreadable or invalid card reads as non-commercial.
LicenceLabel asset_licence(const std::string& session_dir, std::string_view sha);

// Whether any Tone Match asset of the session is non-commercial: the
// session's NC mark (ADR-0321 propagation) is set from this.
bool session_has_nc_asset(const std::string& session_dir);

}  // namespace sonora::tonematch
