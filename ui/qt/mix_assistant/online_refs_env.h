// SPDX-License-Identifier: GPL-3.0-or-later
//
// The machine side of online references: private scratch folders under one
// base, their removal and the start-up sweep, file size, and the two dates.
// The base is a parameter so a test runs in a temporary folder.
#pragma once

#include <QString>

#include "online_ref_model.h"

namespace sonora::ui {

// $XDG_CACHE_HOME/sonora/online-refs, else ~/.cache/sonora/online-refs.
QString default_online_refs_base();

// Folders are made 0700, one per run; `tool_version` is left to the edge
// that runs the downloader (empty here: "yt-dlp").
OnlineRefsEnv make_online_refs_env(const QString& base);

// ~/.local/share/sonora/references.json (the owner's library).
QString default_references_file();

}  // namespace sonora::ui
