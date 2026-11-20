// SPDX-License-Identifier: GPL-3.0-or-later
//
// Relink a missing source (ADR-0301): its own header so operations.h does
// not grow.
#pragma once

#include <string>

#include "sonora/model/model.h"

namespace sonora::model {

// Not undoable, as AddSource: the pool is outside edit undo (ADR-0009), so
// Undo after a relink is the interface sending the previous path back, which
// this operation accepts as it accepts any other (it is its own inverse).
// Rewrites the path of audio source `source`; nothing else of it changes,
// and no region moves. `path` is relative to the session folder, checked as
// AddSource checks it; the engine copies a file chosen outside the folder in
// first (ADR-0018). Refused for a source that is not in the pool or a path
// another source already names. The same path again is accepted and changes
// nothing.
struct RelinkSource {
    Id source = 0;
    std::string path;
};

}  // namespace sonora::model
