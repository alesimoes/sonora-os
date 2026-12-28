// SPDX-License-Identifier: GPL-3.0-or-later
//
// 4x12 oversize: closed, wider and with more air behind each speaker.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel oversize_4x12() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
