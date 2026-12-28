// SPDX-License-Identifier: GPL-3.0-or-later
//
// Warm 25: a 25 W ceramic 12-inch speaker with a light cone and early break-up.
// The figures stand on the speaker tables of the two notes of 2026-12-27 in
// brain/research; a value without a row there is assumed().
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel warm_25() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
