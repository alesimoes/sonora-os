// SPDX-License-Identifier: GPL-3.0-or-later
//
// 4x12 straight: closed, flat front.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel straight_4x12() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
