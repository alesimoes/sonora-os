// SPDX-License-Identifier: GPL-3.0-or-later
//
// When a follower needs no resampling (ADR-0289 §2, ADR-0125): both it and
// the clock master report the same external source (word clock, ADAT,
// S/PDIF), and both report it locked. Then they run off one clock and the
// follower's stream is a fixed-delay copy. Anything less - one internal, a
// source not locked, a card that cannot say - keeps the drift servo, which
// is right on a shared clock too, only not bit-transparent.
//
// The engine does not see drivers/clock (ADR-0007): whoever reads the cards'
// ClockSourceControl fills these in.
#pragma once

#include <cstdint>

namespace sonora {

struct DeviceClock {
    // False: the unit runs on its own crystal (ClockSource::Internal).
    bool external = false;
    // Which external input (clock::ClockSource's number); compared only
    // when both are external.
    uint32_t source = 0;
    // ClockLock::Locked; Unlocked and Unknown are both false.
    bool locked = false;
};

inline bool shares_clock(const DeviceClock& master, const DeviceClock& follower) {
    return master.external && follower.external && master.locked && follower.locked &&
           master.source == follower.source;
}

}  // namespace sonora
