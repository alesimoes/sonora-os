// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Apex sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
#include "sound_harness.h"

int main() {
    using namespace sonora::native::suites::head_sound;
    return run({
        {"apex clean", 8, sw(0), true, 44.4},
        {"apex crunch", 8, sw(1), false, 8.2},
        {"apex lead", 8, sw(2), false, 2.8},
    });
}
