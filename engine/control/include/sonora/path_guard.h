// SPDX-License-Identifier: GPL-3.0-or-later
//
// What this engine's sink can play of ADR-0265's output paths. The model
// takes mono paths, odd starts and overlaps; the engine's PathOut still
// copies a stereo pair over the outputs, so until the engine slice makes it
// add (and fold mono), the real engine refuses the rest by name rather than
// overwrite the Master's mix or write a channel next to a mono path.
// The engine slice removes this guard.
#pragma once

#include <string>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

inline constexpr const char* kPathGuardRefusal =
    "this engine plays stereo, even-pair, exclusive output paths only; direct outputs "
    "arrive with ADR-0265's engine slice";

// Empty when `member`, applied to `at`, leaves only stereo, even-pair paths
// that share no output with each other or the Master; the refusal otherwise.
std::string path_guard_refusal(const model::Snapshot& at, model::MemberRef member);

// The same test on every path of a whole document, as a Load opens it: the
// refusal naming the first bus that fails it, or empty.
std::string path_guard_document_refusal(const model::Snapshot& doc);

}  // namespace sonora
