// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kits a user can pick by name, with no file chooser (ADR-0400 section
// 5): the plugin's kit menu and the Files list both show this.
//
// Two origins. User: the folder on this machine, where the Kit Maker saves
// and where approved hits are installed. Factory: kits Sonora would ship,
// read only. None exists and no folder is defined for them; the place is kept
// so that one made of sounds we may distribute (synthesised, or recorded by
// the owner) needs no contract change. A hit cut from a commercial recording
// is never a factory kit, whatever it is called.
//
// Control threads only: every call touches the disk.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/drumkit/kit.h"

namespace sonora::drumkit {

enum class KitOrigin : std::uint8_t { User, Factory };

struct KitFolders {
    std::string user;     // empty: no home is known, so saving is refused
    std::string factory;  // empty: none shipped
};

// <user data dir>/drum-kits (POSIX: $XDG_DATA_HOME/sonora/drum-kits). Not
// created.
KitFolders system_kit_folders();

struct KitEntry {
    std::string path;
    KitOrigin origin = KitOrigin::User;
    KitInfo info;
    std::uint64_t bytes = 0;
    std::int64_t modified_ns = 0;  // platform::PathStatus::modified_ns
    // Not empty: the file could not be read, and why. It is listed all the
    // same, so a damaged kit can be seen and deleted.
    std::string problem;
};

// The factory's kits, then the user's, each by name. A folder that does not
// exist holds no kits.
std::vector<KitEntry> list_kits(const KitFolders& folders);

// Saves into the user's folder under a file name made from the kit's. With a
// kit of that name there it is refused and `taken` is set, unless `replace`.
bool save_kit(const KitFolders& folders, const DrumKit& kit, bool replace, std::string& path, bool& taken,
              std::string& error);

// A kit file directly inside the user's folder, and nothing else.
bool remove_kit(const KitFolders& folders, const std::string& path, std::string& error);

}  // namespace sonora::drumkit
