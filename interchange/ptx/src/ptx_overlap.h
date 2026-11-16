// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A Pro Tools playlist never holds two clips that start on the same sample:
// placing one over another trims the one underneath. libptformat can still
// list two there, when it reads a crossfade entry as a clip and resolves its
// number to an unrelated region (kick clips on a bass track). Which of the
// two is real is not always knowable (ptx_artefacts.h drops the clear cases),
// so what is left stays and the operator is told which tracks to check.

#include "sonora/interchange/ptx_document.h"

namespace sonora::interchange {

// Appends one line to doc.approximated naming every track that has clips
// sharing a start sample, with the count of clips involved. Changes nothing
// else. No line when no track has any.
void flag_same_start_clips(PtxDocument& doc);

}  // namespace sonora::interchange
