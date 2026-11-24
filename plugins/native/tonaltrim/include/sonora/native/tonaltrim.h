// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim as a native processor (ADR-0333, plan dsp.master_adaptive_eq,
// slice B): the SDK wrapper around sonora::tonaltrim::TonalTrimCore. The
// core owns the fixed hop grid, the analysis, the decisions and the
// linear-phase FIR; this adds the parameter table, smoothing, the exact
// latency declaration (PDC) and an A/B that is level matched.
//
// Quality. Only Live (256 taps, 1024-point analysis, 256 samples of latency
// at 48 kHz) is offered. High (2048 / 512 taps, 1280 samples) measured over
// ADR-0011 3.5 class C (ADR-0333 section 6) and so is not selectable: a
// `quality` parameter is appended to the table, with High as its second
// choice, when a measured run meets the class. Ids are append-only, so
// nothing here changes for a saved session when that happens.
//
// A/B. `bypass` (every processor's, latency-compensated and crossfaded by
// the base) is the A/B switch. `match` moves the wet signal's level to the
// dry one's, by the ratio of their 3 s mean powers, so that the louder of
// the two does not win the comparison; it only ever acts on the wet path.
//
// Target. `target` picks the shape the correctors steer to: Neutral (pink
// noise), two factory tilts, or File, the shape in the "target" file slot
// (JSON, sonora/tonaltrim/target.h; the Master Assistant and a reference
// write the same file). A file is parsed on the control thread that loads
// it; a bad file is refused with its reason and the previous shape and path
// stay. A change of choice or of file glides over 250 ms, never a
// step. Loading a file does not select it: the host sets `target` to File.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_tonaltrim();

namespace tonaltrim_params {
enum : std::uint32_t {
    kBypass = 0,
    kDepth,   // percent: how much of the combined correction is applied
    kRange,   // dB: the ceiling of any band's correction (<= 3 dB)
    kSpeed,   // x: divides the per-band attack and release times
    kTonal,   // percent: 100 = the tonal (slow) corrector only, 0 = peaks only
    kLow,     // Hz: bands centred below stay at 0 dB
    kHigh,    // Hz: bands centred above stay at 0 dB
    kStereo,  // choice: linked, mid/side
    kMatch,   // toggle: level-matched A/B
    kTarget,  // choice: Neutral, Warm, Open, File (the "target" file slot)
    kParamCount,
};
}  // namespace tonaltrim_params

}  // namespace sonora::native
