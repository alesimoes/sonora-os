// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Chime sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
#include "sound_harness.h"

int main() {
    using namespace sonora::native::suites::head_sound;
    return run({
        {"chime", 4, sw(0), true, 36.5},
    });
}
