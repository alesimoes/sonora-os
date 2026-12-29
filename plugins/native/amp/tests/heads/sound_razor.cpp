// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Razor sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
#include "sound_harness.h"

int main() {
    using namespace sonora::native::suites::head_sound;
    return run({
        {"razor clean", 0, sw(0), true, 3.1},
        {"razor crunch", 0, sw(0, true), false, -0.3},
        {"razor lead", 0, sw(2), false, 0.9},
    });
}
