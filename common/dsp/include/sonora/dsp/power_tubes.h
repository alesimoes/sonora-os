// SPDX-License-Identifier: GPL-3.0-or-later
//
// The power valves of the heads (ADR-0417 section 3), as parameters of
// Koren's pentode law (pentode.h), each with where they come from: published
// by Koren for that type, or fitted by us to a few points of a maker's data
// sheet. A fit names the sheet and its largest error over those points beside
// the figures (power_tubes.cpp).
#pragma once

#include "sonora/dsp/circuit.h"
#include "sonora/dsp/pentode.h"

namespace sonora::dsp {

struct PowerTube {
    PentodeDevice device;
    Origin origin = Origin::Assumed;
};

PowerTube tube_6l6gc() noexcept;
PowerTube tube_el34() noexcept;
PowerTube tube_el84() noexcept;
PowerTube tube_kt88() noexcept;

}  // namespace sonora::dsp
