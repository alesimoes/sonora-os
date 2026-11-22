// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Library tab's three lists (spec section 5): the base models of our
// library (read-only here), the tones saved in this session, and the user's
// presets. A tone is a content-addressed model and its card
//
//   <dir>/<sha256>.nam   <dir>/<sha256>.card.json
//
// in the session's assets/tonematch or in the preset folder. The name lives
// in the card, never in the sha256; renaming rewrites the card's `name` and
// nothing else. Control-thread code: file I/O, allocates, never throws.
//
// Refusals are loud and nothing is half done: a model whose bytes do not
// hash to its name is never copied, a tone a plugin of the session uses is
// never deleted, and a copy that is already there is not rewritten.
#pragma once

#include <cstddef>
#include <set>
#include <string>
#include <utility>

#include "sonora/tonematch/model_asset.h"
#include "sonora/ui_tone_match/neural_view.h"

namespace sonora::ui_tone_match {

constexpr std::size_t kToneNameMax = 48;

struct LibraryPaths {
    std::string session_dir;  // empty: no session folder known
    std::string base_dir;     // our base models, per machine
    std::string preset_dir;   // the user library, outside any session
};

// Defaults from the environment: SONORA_TONEMATCH_BASE_DIR and
// SONORA_TONEMATCH_PRESET_DIR, else under $XDG_DATA_HOME/sonora/tonematch
// (or ~/.local/share/sonora/tonematch): "base" and "presets". A base folder
// holding the trainer's manifest.json (training/base_library) is read by its
// manifest; when SONORA_TRAIN_SH is set and that library sits beside it, it is
// the default base folder.
LibraryPaths default_library_paths(const std::string& session_dir);

// 1 to 48 characters, valid UTF-8, no control characters, not only blanks.
bool valid_tone_name(const std::string& name, std::string& why);

// What the plugin would find at load (spec section 8, "Model file missing" and
// "Model file damaged"): no file under the model's name, or bytes that do not
// hash to it.
enum class AssetHealth { Ok, Missing, Damaged };

class ToneLibrary {
public:
    explicit ToneLibrary(LibraryPaths paths) : paths_(std::move(paths)) {}

    void set_session_dir(std::string dir) { paths_.session_dir = std::move(dir); }
    const LibraryPaths& paths() const { return paths_; }

    LibraryView scan() const;
    // Base models that a fit may use (not damaged).
    int usable_base_models() const;

    bool rename_session_tone(const std::string& sha, const std::string& name, std::string& why) const;
    bool rename_preset(const std::string& sha, const std::string& name, std::string& why) const;
    // Refused while `in_use` (the shas the session's plugins name) holds it.
    bool delete_session_tone(const std::string& sha, const std::set<std::string>& in_use, std::string& why) const;
    bool delete_preset(const std::string& sha, std::string& why) const;
    // Session -> preset folder; `name` empty keeps the card's.
    bool save_as_preset(const std::string& sha, const std::string& name, std::string& why) const;
    // Preset folder -> the session's assets/tonematch.
    bool load_preset(const std::string& sha, std::string& why) const;

    AssetHealth session_asset_health(const std::string& sha) const;
    // The asset the plugin state names for a tone of this session (the model
    // and, when its card names one, the eco variant). False without a session.
    bool session_asset(const std::string& sha, tonematch::ToneModelAsset& out) const;

    // The card's name, or "Tone <first 8 hex>" when it has none.
    std::string session_tone_name(const std::string& sha) const;

private:
    LibraryPaths paths_;
};

}  // namespace sonora::ui_tone_match
