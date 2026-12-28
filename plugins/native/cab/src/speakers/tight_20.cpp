// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tight 20: a 20 W ceramic 12-inch speaker.
// The figures stand on the speaker tables of the two notes of 2026-12-27 in
// brain/research; a value without a row there is assumed().
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel tight_20() {
    // Its slice writes it. An empty curve or box: no response.
    return {};
}

}  // namespace sonora::native::cab
