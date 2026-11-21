// SPDX-License-Identifier: GPL-3.0-or-later
//
// The classical separation path (ADR-0165 baseline): harmonic and percussive
// parts by median filtering, from common/stems. It is the fallback when no
// model is installed, and the report says so (ADR-0328 §2).
#pragma once

#include <memory>

#include "sonora/analyze/separation.h"

namespace sonora::analyze {

std::unique_ptr<SeparationBackend> make_hpss_backend();

}  // namespace sonora::analyze
