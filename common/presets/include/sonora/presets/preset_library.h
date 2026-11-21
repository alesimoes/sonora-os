// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two preset tiers (ADR-0330 §4): factory presets shipped read-only in
// `<share>/sonora/presets/<family>/`, and the user's own in
// `<config>/sonora/presets/<family>/` (POSIX: ~/.config/sonora/presets).
// Files are `<slug>-<hash8>.preset.json`; the slug is derived from the name
// and never the label verbatim, so no name reaches a path.
//
// Precedence: the hash is of (family, name), so a user preset saved under a
// factory preset's name gets the same file name and shadows it in list();
// the factory file is never written. Order of list(): factory entries, then
// user entries, each by name (bytewise) then file name.
#pragma once

#include <string>
#include <vector>

#include "sonora/presets/preset.h"
#include "sonora/presets/preset_codec.h"
#include "sonora/presets/preset_files.h"
#include "sonora/presets/preset_validate.h"

namespace sonora::presets {

// Injected so tests (and a portable build) choose the roots; the
// application builds it with system_preset_dirs() (disk_preset_files.h).
struct PresetDirs {
    std::string factory;  // .../share/sonora/presets
    std::string user;     // .../.config/sonora/presets
};

enum class Tier { Factory, User };

struct PresetEntry {
    std::string id;     // "factory/<family>/<file>" or "user/<family>/<file>"
    Tier tier = Tier::Factory;
    Family family = Family::Guitar;
    std::string file;
    std::string name;   // empty when invalid
    bool valid = false;
    std::string reason; // why it is greyed out, when !valid
};

// `<slug>-<hash8>.preset.json` for (family, name).
std::string preset_file_name(Family family, const std::string& name);

class PresetLibrary {
public:
    PresetLibrary(PresetDirs dirs, PresetFiles& files, const PluginCatalog& catalog);

    // Every file of `family` in both tiers; invalid files are listed with
    // their reason, never loaded. False only when a folder could not be read.
    bool list(Family family, std::vector<PresetEntry>& out, std::string& error) const;

    // Loads and validates the preset `id`; an unknown or malformed id, a
    // missing file or an invalid preset is an error with its reason.
    bool get(const std::string& id, Preset& out, std::string& error) const;

    // Validates, then writes atomically into the user tier. Returns the id.
    // A factory-sourced preset may not be written by the user (the agent and
    // Save as store `user` or `agent`).
    bool put(const Preset& p, std::string& id, std::string& error);

    // User tier only; a factory id is refused.
    bool remove(const std::string& id, std::string& error);

private:
    bool list_tier(Tier tier, Family family, std::vector<PresetEntry>& out,
                   std::string& error) const;
    std::string folder(Tier tier, Family family) const;

    PresetDirs dirs_;
    PresetFiles& files_;
    const PluginCatalog& catalog_;
};

}  // namespace sonora::presets
