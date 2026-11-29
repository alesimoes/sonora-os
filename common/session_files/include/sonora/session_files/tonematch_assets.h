// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session half of the Tone Match model asset (ADR-0323 §2, plan
// ai.tone_match_neural §4, slice N2b): the fitted models a session's plugin
// states point at live in "<session>/assets/tonematch/", content-addressed
//
//   <sha256>.nam         the model, sha256(bytes) == its name
//   <sha256>.card.json   its card, named after the model it describes
//   <sha256>.voice.json  a drum Voice, and <sha256>.wav its render (ADR-0325
//                        §2, slice D2b: reserved, copied and checked only)
//
// (the kinds: tonematch_asset_kinds.h). Guitar and drum Tone Match share
// the folder and this code: one copy, one check, one NC mark.
// and travel with the session: Save As, Save Copy In and New from Template
// copy them like the plugin states, so a session never points at a model it
// does not hold. At open the engine checks every model its plugin states
// name and says which is missing or corrupt (held notices, the pattern of
// ADR-0301's missing media); the plugin itself verifies the bytes again when
// it loads them and passes audio through without a model it refused.
//
// The plugin half (plugins/native/tonematch asset_store.h) writes the
// assets; this module only copies and checks them, and needs neither the
// plugin nor a JSON parser: engine/control cannot depend on a plugin.
//
// Control-thread and saver-thread code: file I/O and allocation, never on
// the audio thread, never throws.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/session_files/tonematch_asset_kinds.h"

namespace sonora::session_files {

// The Tone Match asset folder, relative to the session folder.
inline constexpr const char* kToneMatchAssetDir = "assets/tonematch";
// A model is a few MB; a received session naming larger files would have
// Save As copy them. Larger is refused, never truncated.
inline constexpr std::uint64_t kMaxToneMatchAssetBytes = std::uint64_t{64} << 20;
// The one card licence label that is not non-commercial (ADR-0323 §4: the
// other is personal_non_commercial; anything else is unclear, hence NC).
inline constexpr const char* kDistributableLabel = "distributable";

// Whether `name` is "<64 lower-case hex>.nam" (`card` false) or
// "<64 lower-case hex>.card.json" (`card` true); `sha` gets the hex.
bool tonematch_asset_name(std::string_view name, bool card, std::string* sha = nullptr);

// Every model sha a plugin state's bytes name by its session path
// ("assets/tonematch/<sha>.nam", relative or inside an absolute path).
// The state is opaque here: the plugin owns its format.
std::set<std::string> tonematch_references(std::string_view state_bytes);

// What a copy did, for the caller's caution and the tests.
struct ToneMatchCopyReport {
    std::size_t copied = 0;    // written to the destination
    std::size_t present = 0;   // already there with the right bytes
    // "<name>: why" for each source file not copied (corrupt, too large,
    // unreadable, a card that differs from the one already there). The
    // destination keeps what it had; the source is only read.
    std::vector<std::string> refused;
};

// Copies "<from>/assets/tonematch/" into "<to>/assets/tonematch/": only
// regular files with a content-address name, never through a symlink, each
// model's, Voice's and render's bytes hashed as they are copied and refused
// unless they match its name. A file already at the destination with its right bytes is not
// rewritten; a card there with other bytes is kept and the source's refused.
// Each file goes through "<name>.tmp", fdatasync and rename, and the
// directories are synced once at the end, so a kill mid-copy leaves at most
// a ".tmp" (swept by the next copy and ignored by every reader), never a
// partial asset under a content-address name. `made_assets` is set when this
// call created "<to>/assets" (a failed Save As removes it).
// False with `why` only when the destination could not be written or
// synced; refused source files are not a failure.
bool copy_tonematch_assets(const std::string& from, const std::string& to,
                           bool (*sync_directory)(const std::string&), ToneMatchCopyReport& report,
                           std::string& why, bool* made_assets = nullptr);

// Deletes "<folder>/assets/tonematch/*.tmp" (an interrupted copy or import).
// A symlink is never followed or removed. How many went.
int sweep_tonematch_partials(const std::string& folder);

enum class ToneMatchAssetFault { Missing, Corrupt };

struct ToneMatchAssetIssue {
    std::string sha256;
    ToneMatchAssetFault fault = ToneMatchAssetFault::Missing;
    std::string file;  // "<sha>.nam", "<sha>.voice.json" or "<sha>.wav"
};

// The content-addressed files `files` names ("<sha><suffix>", cards
// ignored) that "<folder>/assets/tonematch/" does not hold with the bytes
// their name hashes, in name order.
std::vector<ToneMatchAssetIssue> check_tonematch_asset_files(const std::string& folder,
                                                             const std::set<std::string>& files);

// The models `shas` names that "<folder>/assets/tonematch/" does not hold
// with the bytes their name hashes, in sha order.
std::vector<ToneMatchAssetIssue> check_tonematch_assets(const std::string& folder,
                                                        const std::set<std::string>& shas);

// Every asset file (model, Voice, render) the document's plugin states
// name, read from "<folder>/Plugin State/".
std::set<std::string> tonematch_files_named(const std::string& folder, const model::Snapshot& document);

// Every model the document's plugin states name, read from
// "<folder>/Plugin State/". A state file that cannot be read names nothing
// here: its own loss is the plugin host's notice.
// Also the models a state holds as plugin files (tonematch_plugin_files.h).
std::set<std::string> tonematch_models_named(const std::string& folder, const model::Snapshot& document);

// The card of any model in "<folder>/assets/tonematch/" marks it
// non-commercial (tonematch_card_non_commercial(): its label, or a drum
// separator's licence). Unclear means excluded (ADR-0011 §4.6), as
// the plugin half reads it: a model without a readable card counts as NC.
bool session_has_nc_asset(const std::string& folder);

// What the operator is told when `document` opens in `folder`: one line per
// missing or corrupt asset its plugin states name, by its file (the plugin passes audio
// through without it), and one line when the session holds a
// personal-non-commercial model (use is allowed; distribution is not).
// Both places a model may be are read: "assets/tonematch" named by a state's
// bytes, and "Plugin Files" named by a state's files.
std::vector<std::string> tonematch_open_notices(const std::string& folder, const model::Snapshot& document);

}  // namespace sonora::session_files
