// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Brass sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
#include "sound_harness.h"

int main() {
    using namespace sonora::native::suites::head_sound;
    return run({
        {"brass jumpered", 1, sw(0), false, 19.7},
        {"brass cascade", 1, sw(0, false, true), false, 2.0},
    });
}
