// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ribbon: a figure of eight, flat and falling at the top, with the most proximity effect.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel ribbon_mic() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
