// SPDX-License-Identifier: GPL-3.0-or-later
//
// The six speakers' coils, from their makers' impedance curves and resistances;
// a value without a row in the note is assumed(). Slice L1 writes them.
#include "cab_load.h"

namespace sonora::native::cab {

CoilModel coil(std::uint32_t) noexcept { return {}; }

}  // namespace sonora::native::cab
