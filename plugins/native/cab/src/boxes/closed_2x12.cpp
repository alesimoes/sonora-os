// SPDX-License-Identifier: GPL-3.0-or-later
//
// 2x12 closed: two speakers. No size was found for its original: assumed.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel closed_2x12() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
