// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Forge sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
#include "sound_harness.h"

int main() {
    using namespace sonora::native::suites::head_sound;
    return run({
        {"forge lead", 6, sw(0, false, false, true), false, 0.0},
        {"forge rhythm", 6, sw(1), true, 25.9},
    });
}
