// SPDX-License-Identifier: GPL-3.0-or-later
//
// The file side of Locate (ADR-0301), without Qt: which path a RelinkSource
// carries for the file the operator chose, and the folder browsing that
// choice is made in (the appliance has no desktop file dialog).
//
// A session never points outside its own folder (ADR-0018), so a file chosen
// elsewhere is copied into "<folder>/Audio Files/" first, under a name that
// does not overwrite anything, written as ".part" and renamed so a half copy
// is never taken for the file.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui {

// `rel` is the '/'-separated path relative to `folder` that names `chosen`:
// itself when it lies inside the folder, else its copy. False, with `why`,
// when `chosen` is not a readable file or the copy failed (nothing is left
// behind then). `copied` says whether a copy was made.
bool relink_path_for(const std::string& folder, const std::string& chosen, std::string& rel,
                     bool& copied, std::string& why);

struct BrowseItem {
    std::string path;
    std::string name;
    bool directory = false;
};

// The sub-folders and the .wav/.bwf files of `dir`, folders first, each
// group by name. Empty for a folder that cannot be read.
std::vector<BrowseItem> browse_audio(const std::string& dir);

}  // namespace sonora::ui
