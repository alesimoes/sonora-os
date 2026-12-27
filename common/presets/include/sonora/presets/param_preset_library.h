// SPDX-License-Identifier: GPL-3.0-or-later
//
// The presets of the native plug-ins in two tiers (ADR-0393): factory ones,
// read only, handed over as bytes by whoever ships them; and the user's, one
// file each in <root>/<plugin>/, through the PresetFiles seam. A file's name
// is a hash of the preset's name, so no typed text reaches a path.
//
// Not for the audio thread: every call may touch the disk.
#pragma once

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "sonora/presets/param_preset.h"
#include "sonora/presets/preset_files.h"

namespace sonora::presets {

struct ParamPresetEntry {
    std::string id;  // "factory:<name>" or "user:<file>"; opaque to callers
    bool user = false;
    ParamPreset preset;
};

struct ParamPresetList {
    std::set<std::string> keep;             // the factory file's
    std::vector<ParamPresetEntry> entries;  // factory in file order, then the user's by name
    // Files that could not be read, each with its reason. The others are
    // still listed: one damaged file does not hide a user's whole library.
    std::vector<std::string> problems;
};

class ParamPresetLibrary {
public:
    // The factory file of a plug-in; false when it ships none, which is not
    // an error.
    using FactorySource = std::function<bool(const std::string& native, std::string& bytes)>;

    // `user_root` empty: no folder is known for this user, so saving is
    // refused and the factory tier still lists.
    ParamPresetLibrary(FactorySource factory, std::string user_root, PresetFiles& files);

    ParamPresetList list(const std::string& native) const;

    // Saves in the user tier. A user preset of the same name is replaced
    // only with `replace`; without it `taken` says that is why it was
    // refused. A factory preset's name is refused: two rows of the menu
    // would read the same.
    bool save(const std::string& native, const ParamPreset& preset, bool replace, std::string& id,
              bool& taken, std::string& error);

    // The user tier only.
    bool remove(const std::string& native, const std::string& id, std::string& error);

private:
    std::string folder(const std::string& native) const;
    void list_factory(const std::string& native, ParamPresetList& out) const;
    void list_user(const std::string& native, ParamPresetList& out) const;

    FactorySource factory_;
    std::string user_root_;
    PresetFiles& files_;
};

}  // namespace sonora::presets
