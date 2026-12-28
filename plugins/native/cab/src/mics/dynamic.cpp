// SPDX-License-Identifier: GPL-3.0-or-later
//
// Dynamic: a small moving-coil cardioid with a presence rise.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel dynamic_mic() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
