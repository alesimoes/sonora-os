// SPDX-License-Identifier: GPL-3.0-or-later
//
// Condenser: a large-diaphragm cardioid, the widest range of the four.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel condenser_mic() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
