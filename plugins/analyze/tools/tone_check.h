// SPDX-License-Identifier: GPL-3.0-or-later
//
// ampcab-tone-profile --check (ADR-0072 §3): for every capture in the
// manifest, its profile must exist and be fresh against the card's digest
// now. Never writes, never recomputes, never skips a stale profile.
// Offline: allocates and reads files.
#pragma once

#include <string>
#include <vector>

namespace sonora::analyze {

struct ToneCheckPaths {
    std::string captures;  // directory holding the capture files
    std::string cards;     // brain/models
    std::string profiles;  // <id>.json per capture
};

// 0 all fresh (also nothing installed), 1 stale/missing/unreadable with
// `error` naming the capture id.
int check_tone_profiles(const ToneCheckPaths& paths, const std::vector<std::string>& ids, std::string& error);

}  // namespace sonora::analyze
