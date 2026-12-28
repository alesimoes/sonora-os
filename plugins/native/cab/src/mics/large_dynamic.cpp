// SPDX-License-Identifier: GPL-3.0-or-later
//
// Large dynamic: a moving-coil cardioid with a large diaphragm and full lows.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel large_dynamic_mic() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
