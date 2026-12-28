// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice K1 of planning/plans/native-classic-heads.md writes this file. Until
// then there is no response, and AS Cab plays its built-in one in its place.
#include "cab_model.h"

namespace sonora::native::cab {

bool miked_magnitude_db(const CabSetup&, const float*, float*, std::uint32_t) noexcept { return false; }

std::vector<float> miked_response(const CabSetup&) { return {}; }

}  // namespace sonora::native::cab
