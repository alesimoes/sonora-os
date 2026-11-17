// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// libptformat hands back one entry per channel, with no stereo flag. A Pro
// Tools stereo track is two entries with the same name, or a dual-mono pair
// named "X.L" / "X.R"; this folds them into one 2-channel PtxTrack.

#include "sonora/interchange/ptx_document.h"

namespace sonora::interchange {

// Pairs adjacent mono tracks and their regions (same position, offset and
// length; same file, or files that differ only by the .L/.R or .1/.2 token).
// Idempotent. A region with no partner is carried on both channels and
// counted in doc.approximated.
void pair_stereo_tracks(PtxDocument& doc);

}  // namespace sonora::interchange
