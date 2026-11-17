// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The rule moved to common/model so Combine to Stereo and the importers share
// it (ADR-0279 section 1); this keeps the import's callers compiling.

#include "sonora/model/stereo_pair.h"

namespace sonora::interchange {
using sonora::model::stereo_names_pair;
}  // namespace sonora::interchange
