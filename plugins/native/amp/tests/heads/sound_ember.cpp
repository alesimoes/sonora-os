// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Ember sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
#include "sound_harness.h"

int main() {
    using namespace sonora::native::suites::head_sound;
    return run({
        {"ember", 7, sw(0), false, 1.7},
    });
}
